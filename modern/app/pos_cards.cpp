// PosService: cards taken on a reader (a Stripe smart reader, or the simulated
// one). The terminal's reader collects the card; this side prepares the
// charge, records the approved payment, hands readers their connection
// tokens, and refunds a card payment taken back. The store's Stripe secret
// key never leaves this computer (PosShared::stripeConnectionToken / stripeRefund).

#include "app/pos_json.hh"
#include "app/pos_service.hh"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonDocument>
#include <QLocale>
#include <QPointer>
#include <QRegularExpression>
#include <QDateTime>
#include <QUrl>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace vt::core;

namespace vt::app {

namespace {

QString cardText(const Payment &p)
{
    if (p.last4.empty())
        return {};
    QString brand = qs(p.cardBrand);
    if (!brand.isEmpty())
        brand[0] = brand[0].toUpper();
    return (brand.isEmpty() ? QString() : brand + u' ') + u"•••• "_s + qs(p.last4);
}

} // namespace

QString PosService::terminalCardReader() const
{
    for (const TerminalConfig &t : s_->settings.terminals)
        if (qs(t.name) == terminal_)
            return qs(t.cardReader);
    return {};
}

QVariantMap PosService::cardCharge(const QString &tenderId)
{
    const auto no = [&](const QString &why) {
        emit notice(why);
        return QVariantMap{{u"ok"_s, false}, {u"error"_s, why}};
    };
    const Tender *t = s_->settings.tender(ss(tenderId));
    if (!t || t->kind != TenderKind::Card)
        return {{u"ok"_s, false}, {u"notCard"_s, true}};   // not for the reader: paid as usual
    if (!can(QString::fromLatin1(perm::Settle)))
        return no(tr("Taking payments needs permission."));
    Check *c = current();
    if (!c)
        return no(tr("No check is open."));
    if (forAnotherDay(*c))
        return no(tr("This order is for %1: take the payment that day.").arg(dueText(c->dueAt)));
    const Totals totals = c->totals(s_->settings.tax);
    if (totals.balance.cents() <= 0)
        return no(tr("Nothing is owed on this check."));
    Money amount = entry_.isEmpty() ? totals.balance : Money::fromCents(entry_.toLongLong());
    if (amount.cents() <= 0)
        return no(tr("Enter an amount."));
    if (amount > totals.balance)
        amount = totals.balance;   // a card isn't over-tendered
    // A tip the guest chose on the customer display goes on their card.
    const Money tip = tipChoice_.chosen && tipChoice_.checkId == c->id ? tipFor(*c) : Money();
    QVariantMap surcharge;
    if (const std::int64_t bp = surchargeBp(); bp > 0) {
        // What a credit card adds (not a debit or prepaid one: the reader says which).
        surcharge = {{u"surchargeCents"_s, qint64(amount.percent(bp).cents())}, {u"surchargeBp"_s, qint64(bp)},
                     {u"surchargeNotice"_s, surchargeNotice()},
                     // What each kind of card pays, on the screen while it waits.
                     {u"cardKinds"_s, tr("Credit card %1 · debit card %2")
                                          .arg(format(amount + tip + amount.percent(bp)), format(amount + tip))}};
    }
    QVariantMap out{{u"ok"_s, true}, {u"tenderId"_s, tenderId}, {u"checkId"_s, qint64(c->id)},
            {u"amountCents"_s, qint64(amount.cents())}, {u"tipCents"_s, qint64(tip.cents())},
            {u"currency"_s, qs(s_->settings.cardCurrency)},
            {u"description"_s, u"%1 #%2"_s.arg(qs(c->label)).arg(c->id)},
            {u"amount"_s, format(amount + tip)},
            // While the internet is down (a Stripe reader): up to these (0: not at all).
            {u"offlineMax"_s, s_->settings.offlineCards ? qint64(s_->settings.offlineCardMax) : 0},
            {u"offlineTotal"_s, s_->settings.offlineCards ? qint64(s_->settings.offlineCardTotal) : 0}};
    out.insert(surcharge);
    return out;
}

std::int64_t PosService::surchargeBp() const
{
    // Never over what the store's state allows (it may have changed since).
    return std::min(s_->settings.surchargeBp, surchargeCapBp(s_->settings.laborState));
}

QString PosService::surchargeNotice() const
{
    return tr("A %1% surcharge is added to credit cards. Debit cards: none.")
        .arg(QLocale().toString(double(surchargeBp()) / 100.0, 'g', 3));
}

bool PosService::recordCardPayment(const QVariantMap &r)
{
    if (!require(perm::Settle, tr("Taking payments")))
        return false;
    if (const QString no = cardClaimProblem(r); !no.isEmpty())
        return fail(no);
    if (!addCardPayment(r))
        return false;
    checkCardWithStripe(r.value(u"reference"_s).toString(), r.value(u"amountCents"_s).toLongLong());
    closeForGuest();
    return true;
}

// What a screen says its card reader took, before it goes on a check: a
// Stripe payment's id (it goes in Stripe's addresses), a card taken offline
// only where the store takes them, a pretend reader only where the store has
// no Stripe (or in practice).
QString PosService::cardClaimProblem(const QVariantMap &r) const
{
    const QString processor = r.value(u"processor"_s).toString();
    if (r.value(u"offline"_s).toBool()) {
        static const QRegularExpression local(u"^[A-Za-z0-9_-]{1,80}$"_s);
        if (!local.match(r.value(u"localRef"_s).toString()).hasMatch())
            return tr("The card reader didn't say which payment it was.");
        if (!s_->settings.offlineCards)
            return tr("This store doesn't take cards offline: refund it in Stripe, or take it again.");
        return {};
    }
    if (processor == u"stripe")
        return isStripeId(r.value(u"reference"_s).toString()) ? QString() : tr("That isn't a Stripe payment.");
    const auto it = s_->open.find(r.value(u"checkId"_s).toLongLong());
    if (!s_->settings.stripeSecretKey.empty() && !(it != s_->open.end() && it->second.training))
        return tr("Cards go through the store's card readers.");
    return {};
}

// A card a screen says Stripe approved: Stripe is asked. Not what was said
// (no such payment, less, or not approved): the payment is flagged for a
// manager, and Loss Watch sees it. (Without the store's key: nothing to ask.)
void PosService::checkCardWithStripe(const QString &reference, std::int64_t cents, bool held)
{
    if (!isStripeId(reference) || !s_->stripeCall || s_->settings.stripeSecretKey.empty())
        return;
    PosShared *shared = s_;
    QPointer<PosService> self(this);
    const QString currency = qs(s_->settings.cardCurrency).toLower();
    s_->stripeCall(u"GET"_s, u"/v1/payment_intents/%1"_s.arg(reference), {},
                   [shared, self, reference, cents, held, currency](const QJsonObject &pi, const QString &error) {
        if (pi.isEmpty() && !error.isEmpty())
            return;   // Stripe not reached: nothing known either way
        const QString status = pi.value(u"status").toString();
        const qint64 got = status == u"succeeded"          ? pi.value(u"amount_received").toInteger()
                         : status == u"requires_capture" ? pi.value(u"amount_capturable").toInteger()
                                                           : 0;
        const bool ok = error.isEmpty() && got >= cents && (held || status == u"succeeded")
                        && (currency.isEmpty() || pi.value(u"currency").toString().toLower() == currency);
        if (ok)
            return;
        const std::string ref = ss(reference);
        const auto flag = [&](Check &c) {
            bool found = false;
            for (Payment &p : c.payments)
                if (p.reference == ref && p.offline.empty()) {
                    p.offline = "unverified";
                    found = true;
                }
            if (qs(c.hold.reference) == reference) {
                c.hold = {};
                found = true;
            }
            if (!found)
                return false;
            c.note(QDateTime::currentMSecsSinceEpoch(), "Stripe",
                   ss(tr("Stripe has no such card payment (%1): %2").arg(reference, error.isEmpty() ? status : error)), "pay");
            shared->noteProblem("cardUnverified", c.label, ss(reference));
            qWarning().noquote() << "A card payment Stripe doesn't know:" << reference << "on" << qs(c.label);
            if (self)
                self->saveAnyCheck(c);
            else if (shared->sink)
                shared->sink->saveCheck(c);
            return true;
        };
        for (auto &[id, c] : shared->open)
            if (flag(c))
                break;
        for (Check &c : shared->closedToday)
            if (flag(c))
                break;
        ++shared->adminRevision;
        emit shared->adminChanged();
        emit shared->dayChanged();
    });
}

bool PosService::addCardPayment(const QVariantMap &r)
{
    // Taken offline: no Stripe id yet; known by the reader's own until it's sent.
    const bool offline = r.value(u"offline"_s).toBool();
    const QString reference = offline ? (r.value(u"localRef"_s).toString().isEmpty()
                                             ? QString() : u"offline:"_s + r.value(u"localRef"_s).toString())
                                      : r.value(u"reference"_s).toString();
    if (reference.isEmpty())
        return fail(tr("The card reader didn't say which payment it was."));
    // The same approval twice (a resend after a dropped connection): once.
    const auto has = [&](const Check &c) {
        return std::ranges::any_of(c.payments, [&](const Payment &p) { return qs(p.reference) == reference; });
    };
    for (const auto &[id, c] : s_->open)
        if (has(c))
            return true;
    for (const Check &c : s_->closedToday)
        if (has(c))
            return true;
    const auto it = s_->open.find(r.value(u"checkId"_s).toLongLong());
    if (it == s_->open.end())
        return fail(tr("The check for this card payment is closed: look it up in Stripe and refund it there."));
    Check &c = it->second;
    const Tender *t = s_->settings.tender(ss(r.value(u"tenderId"_s).toString()));
    if (!t || t->kind != TenderKind::Card)
        t = nullptr;
    if (!t)
        for (const Tender &x : s_->settings.tenders)
            if (x.kind == TenderKind::Card && !t)
                t = &x;
    if (!t)
        return fail(tr("Set up a card payment type first (Manager -> Payment Types)."));
    const Money tip = Money::fromCents(std::max<qint64>(0, r.value(u"tipCents"_s).toLongLong()));
    // A credit card's surcharge (the reader added it: it said "credit").
    const QString funding = r.value(u"funding"_s).toString();
    const Money surcharge = Money::fromCents(std::max<qint64>(0, r.value(u"surchargeCents"_s).toLongLong()));
    // What was charged, less the tip and the surcharge, pays toward the check.
    const Money charged = Money::fromCents(r.value(u"amountCents"_s).toLongLong());
    const Money amount = charged - tip - surcharge;
    if (amount.cents() <= 0)
        return fail(tr("The card reader approved nothing."));
    Payment &paid = c.addPayment(*t, amount);
    paid.tip = tip;
    paid.reference = ss(reference);
    paid.processor = ss(r.value(u"processor"_s).toString());
    paid.cardBrand = ss(r.value(u"brand"_s).toString().toLower());
    paid.last4 = ss(r.value(u"last4"_s).toString().right(4));
    paid.surcharge = surcharge;
    paid.surchargeBp = surcharge.cents() > 0 ? surchargeBp() : 0;
    paid.funding = ss(funding);
    if (offline)
        paid.offline = "waiting";
    askSignature(c, paid);
    const QString card = cardText(paid);
    noteEvent(c, (offline ? tr("Card taken offline (sent to Stripe when the internet is back): %1 %2%3")
                          : tr("Card approved: %1 %2%3"))
                     .arg(card.isEmpty() ? qs(t->name) : card, format(amount),
                          (tip.cents() ? tr(" + %1 tip").arg(format(tip)) : QString())
                  + (surcharge.cents() ? tr(" + %1 credit card surcharge").arg(format(surcharge)) : QString())),
              "pay", amount);
    if (c.id == currentId_) {
        entry_.clear();
        emit entryChanged();
    }
    emit notice(tr("Approved: %1").arg(card.isEmpty() ? format(charged) : card + u"  "_s + format(charged)));
    changed(c);
    return true;
}

// --- the guest's signature --------------------------------------------------------------

void PosService::askSignature(const Check &c, const Payment &p)
{
    const std::string &when = s_->settings.signature;
    if (p.kind != TenderKind::Card || c.training || when == "never"
        || (when == "over" && (p.amount + p.tip).cents() < s_->settings.signatureOver))
        return;
    signatureAsk_ = {c.id, p.id, p.amount + p.tip};
    emit checkChanged();
}

bool PosService::customerSign(const QString &strokes)
{
    if (signatureAsk_.checkId == 0)
        return fail(tr("No signature was asked for."));
    // Points on the pad, nothing else, and not a book of them.
    static const QRegularExpression shape(u"^(-|[0-9, ;]{3,24000})$"_s);
    if (!shape.match(strokes).hasMatch())
        return fail(tr("That signature can't be kept."));
    Check *c = nullptr;
    bool closed = false;
    if (auto it = s_->open.find(signatureAsk_.checkId); it != s_->open.end())
        c = &it->second;
    for (Check &x : s_->closedToday)
        if (!c && x.id == signatureAsk_.checkId) {
            c = &x;
            closed = true;
        }
    Payment *p = nullptr;
    if (c)
        for (Payment &x : c->payments)
            if (x.id == signatureAsk_.paymentId)
                p = &x;
    signatureAsk_ = {};
    if (!c || !p) {
        emit checkChanged();
        return fail(tr("That payment is gone."));
    }
    p->signature = ss(strokes);
    noteEvent(*c, strokes == u"-" ? tr("Signature skipped") : tr("Signed on screen"), "pay");
    // (A paid check is only kept: nothing on it is worked out again.)
    if (!closed)
        changed(*c);
    else if (s_->sink)
        s_->sink->saveCheck(*c);
    emit checkChanged();
    return true;
}

// --- cards taken offline ----------------------------------------------------------------

// A card taken offline has reached Stripe ("ok", with its pi_ id) or not
// ("declined" by the bank, or "failed"): the payment says so, and a decline
// is a manager's to deal with (the store didn't get that money).
bool PosService::cardForwarded(const QVariantMap &r)
{
    const std::string ref = "offline:" + ss(r.value(u"localRef"_s).toString());
    const QString status = r.value(u"status"_s).toString();
    for (Check *c : checksToday())
        for (Payment &p : c->payments) {
            if (p.reference != ref)
                continue;
            if (status == u"ok") {
                const QString id = r.value(u"id"_s).toString();
                if (!isStripeId(id))
                    return fail(tr("That isn't a Stripe payment."));
                p.reference = ss(id);
                p.offline.clear();
                checkCardWithStripe(id, (p.amount + p.tip + p.surcharge).cents());
                c->note(now(), "Stripe", ss(tr("Card payment sent to Stripe: %1").arg(qs(p.reference))), "pay");
                if (!c->receiptEmail.empty() && !c->receiptEmailSent) {
                    const std::int64_t id = c->id;
                    QTimer::singleShot(0, this, [this, id] { s_->receiptTried.erase(id); emailReceiptNow(id); });
                }
            } else {
                p.offline = "declined";
                c->note(now(), "Stripe", ss(tr("Card declined once sent to Stripe: %1 %2 (%3)")
                                               .arg(cardText(p), format(p.amount + p.tip), r.value(u"error"_s).toString())),
                        "pay");
                emit notice(tr("A card taken offline was declined: %1, %2. See the alert.").arg(qs(c->label), format(p.amount + p.tip)));
            }
            saveAnyCheck(*c);
            ++s_->adminRevision;
            emit s_->adminChanged();
            emit s_->dayChanged();
            return true;
        }
    return fail(tr("No card payment taken offline matches that."));
}

QVariantList PosService::cardAlerts() const
{
    QVariantList out;
    if (!can(QString::fromLatin1(perm::Manager)))
        return out;
    for (const Check *c : const_cast<PosService *>(this)->checksToday())
        for (const Payment &p : c->payments)
            if (p.offline == "declined")
                out.append(QVariantMap{{u"ref"_s, qs(p.reference)}, {u"checkId"_s, qint64(c->id)},
                                       {u"text"_s, tr("%1: a card taken offline was declined (%2, %3). The store didn't get that money: ask the guest to pay again if you can.")
                                                       .arg(qs(c->label), cardText(p), format(p.amount + p.tip))}});
            else if (p.offline == "unverified")
                out.append(QVariantMap{{u"ref"_s, qs(p.reference)}, {u"checkId"_s, qint64(c->id)},
                                       {u"text"_s, tr("%1: a screen recorded a card payment Stripe doesn't have (%2, %3). The store may not have that money: look it up in Stripe.")
                                                       .arg(qs(c->label), cardText(p), format(p.amount + p.tip))}});
    return out;
}

bool PosService::seeCardAlert(const QString &ref)
{
    if (!require(perm::Manager, tr("Card alerts")))
        return false;
    for (Check *c : checksToday())
        for (Payment &p : c->payments)
            if (qs(p.reference) == ref && (p.offline == "declined" || p.offline == "unverified")) {
                p.offline = "seen";
                c->note(now(), user() ? user()->name : std::string(), ss(tr("Declined card: dealt with")), "pay");
                saveAnyCheck(*c);
                ++s_->adminRevision;
                emit s_->adminChanged();
                return true;
            }
    return fail(tr("That alert is gone."));
}

// Open checks and today's closed ones.
std::vector<Check *> PosService::checksToday()
{
    std::vector<Check *> out;
    for (auto &[id, c] : s_->open)
        out.push_back(&c);
    for (Check &c : s_->closedToday)
        out.push_back(&c);
    return out;
}

void PosService::saveAnyCheck(Check &c)
{
    if (c.status == CheckStatus::Closed) {
        if (s_->sink)
            s_->sink->saveCheck(c);
    } else {
        changed(c);
    }
}

// Stripe's offline mode for the store's readers (its default Terminal configuration).
void PosService::setStripeOffline(bool on)
{
    if (s_->settings.stripeSecretKey.empty()) {
        if (on)
            emit notice(tr("Set the store's Stripe key too: then the readers can take cards offline."));
        return;
    }
    stripe(u"GET"_s, u"/v1/terminal/configurations"_s, u"is_account_default=true&limit=1"_s,
           [this, on](const QJsonObject &list, const QString &error) {
        const QString id = list.value(u"data").toArray().first().toObject().value(u"id").toString();
        const QString path = id.isEmpty() ? u"/v1/terminal/configurations"_s : u"/v1/terminal/configurations/%1"_s.arg(id);
        if (!error.isEmpty()) {
            emit notice(tr("Stripe: %1").arg(error));
            return;
        }
        stripe(u"POST"_s, path, on ? u"offline[enabled]=true"_s : u"offline[enabled]=false"_s,
               [this, on](const QJsonObject &, const QString &error) {
            emit notice(!error.isEmpty() ? tr("Stripe: %1").arg(error)
                        : on ? tr("Stripe readers can take cards offline now (after they reconnect).")
                             : tr("Stripe readers need the internet for cards again."));
        });
    });
}

void PosService::requestReaderToken()
{
    const int seq = ++readerTokenSeq_;
    const auto done = [this, seq](const QString &token, const QString &error) {
        readerToken_ = {{u"seq"_s, seq}, {u"token"_s, token}, {u"error"_s, error}};
        emit sessionChanged();
    };
    if (!s_->stripeConnectionToken || s_->settings.stripeSecretKey.empty()) {
        done({}, tr("The store's Stripe key isn't set (Manager -> Store Settings)."));
        return;
    }
    QPointer<PosService> self(this);
    s_->stripeConnectionToken([self, done](const QString &token, const QString &error) {
        if (self)
            done(token, error);
    });
}

PosService::RefundStart PosService::refundCardPayment(const Check &c, const Payment &p)
{
    // Practice payments, and cards typed in by hand, just come off.
    if (p.processor != "stripe" || p.reference.empty() || c.training)
        return RefundStart::NotNeeded;
    if (!s_->stripeRefund || s_->settings.stripeSecretKey.empty()) {
        fail(tr("Refunding a card needs the store's Stripe key (Store Settings), or refund it in the Stripe Dashboard."));
        return RefundStart::CantNow;
    }
    if (refunding_.contains(p.id)) {
        fail(tr("That refund is on its way."));
        return RefundStart::CantNow;
    }
    refunding_.insert(p.id);
    emit notice(tr("Refunding %1…").arg(format(p.amount + p.tip + p.surcharge)));
    // Finished by the store, even if this terminal is gone by then.
    QPointer<PosService> self(this);
    PosShared *shared = s_;
    const std::int64_t checkId = c.id, paymentId = p.id;
    const std::string who = user() ? user()->name : std::string();
    const QString label = format(p.amount + p.tip + p.surcharge);
    // (The whole payment, once: sent again, Stripe refunds it once.)
    const QString once = u"%1-pay-%2-%3"_s.arg(qs(s_->settings.serverId)).arg(c.id).arg(p.id);
    s_->stripeRefund(qs(p.reference), (p.amount + p.tip + p.surcharge).cents(), once,
                     [self, shared, checkId, paymentId, who, label](const QString &refundId, const QString &error) {
        if (self)
            self->refunding_.erase(paymentId);
        const auto it = shared->open.find(checkId);
        if (!error.isEmpty() || it == shared->open.end()) {
            if (self)
                self->fail(error.isEmpty() ? tr("The check closed before the refund came back: check Stripe.")
                                           : tr("The refund didn't go through: %1").arg(error));
            return;
        }
        Check &check = it->second;
        const auto paid = std::ranges::find(check.payments, paymentId, &Payment::id);
        if (paid == check.payments.end())
            return;
        const Payment removed = *paid;   // NOLINT(performance-unnecessary-copy-initialization): removed next
        check.removePayment(paymentId);
        check.note(shared->now(), who, ss(tr("Card refunded: %1 %2 (%3)").arg(cardText(removed), label, refundId)),
                   "unpay", removed.amount);
        if (shared->sink)
            shared->sink->saveCheck(check);
        emit shared->checksChanged();
        if (self) {
            emit self->notice(tr("Refunded %1").arg(label));
            emit self->checkChanged();
        }
    });
    return RefundStart::Started;
}

} // namespace vt::app

// --- a countertop reader, run from the store's computer ----------------------------
//
// The register asks for a card; the store creates the PaymentIntent, sends it
// to the reader beside the register (Stripe's server-driven integration),
// asks Stripe how it's going every 1.5 seconds, and records the payment
// when the reader says so. Nothing depends on the register staying connected.

namespace vt::app {

namespace {

QString form(std::initializer_list<std::pair<QString, QString>> fields)
{
    QStringList out;
    for (const auto &[k, v] : fields)
        out << QString::fromLatin1(QUrl::toPercentEncoding(k, "[]")) + u'=' + QString::fromLatin1(QUrl::toPercentEncoding(v));
    return out.join(u'&');
}

constexpr int kCounterPollMs = 1500;
constexpr int kCounterGiveUpPolls = 200;   // five minutes

} // namespace

QString PosService::counterReaderId() const
{
    const QString reader = terminalCardReader();
    return reader.startsWith(u"counter:"_s) ? reader.mid(8) : QString();
}

QString PosService::counterReaderLabel(const QString &id) const
{
    for (const PosSettings::StripeReader &r : s_->settings.stripeReaders)
        if (qs(r.id) == id)
            return qs(r.label);
    return id;
}

void PosService::stripe(const QString &method, const QString &path, const QString &body,
                        std::function<void(const QJsonObject &, const QString &)> done)
{
    if (!s_->stripeCall) {
        done({}, tr("This computer can't reach Stripe."));
        return;
    }
    QPointer<PosService> self(this);
    s_->stripeCall(method, path, body, [self, done = std::move(done)](const QJsonObject &r, const QString &e) {
        if (self)
            done(r, e);
    });
}

void PosService::counterDone(const QString &message)
{
    counterPoll_.stop();
    counter_.clear();
    emit sessionChanged();
    if (!message.isEmpty())
        emit notice(message);
    if (counterHeir_)
        deleteLater();   // its terminal's card is settled
}

void PosService::adoptCounterCharge(const QVariantMap &state)
{
    counterHeir_ = true;
    counter_ = state;
    counter_.insert(u"status"_s, u"waiting"_s);
    counterPolls_ = 0;
    connect(&counterPoll_, &QTimer::timeout, this, &PosService::pollCounter, Qt::UniqueConnection);
    counterPoll_.start(kCounterPollMs);
}

bool PosService::startCounterCharge(const QString &tenderId)
{
    const QString reader = counterReaderId();
    if (reader.isEmpty())
        return fail(tr("This screen has no card reader beside it (Manager -> Terminals)."));
    if (s_->settings.stripeSecretKey.empty())
        return fail(tr("The store's Stripe key isn't set (Manager -> Store Settings)."));
    if (!counter_.isEmpty())
        return fail(tr("The card reader is already taking a card."));
    const QVariantMap charge = cardCharge(tenderId);
    if (charge.value(u"notCard"_s).toBool())
        return tender(tenderId);   // cash, a discount...: as usual
    if (!charge.value(u"ok"_s).toBool())
        return false;
    return startCounter(charge);
}

bool PosService::startCounter(const QVariantMap &charge)
{
    const QString reader = counterReaderId();
    // A tab's hold: set aside, charged when the tab closes (raised then if need be).
    const bool hold = charge.value(u"hold"_s).toBool();
    const qint64 total = charge.value(u"amountCents"_s).toLongLong() + charge.value(u"tipCents"_s).toLongLong();
    counter_ = charge;
    counter_.insert(u"status"_s, u"starting"_s);
    counter_.insert(u"reader"_s, reader);
    counter_.insert(u"readerLabel"_s, counterReaderLabel(reader));
    counter_.insert(u"test"_s, s_->settings.stripeSecretKey.starts_with("sk_test_")
                                   || s_->settings.stripeSecretKey.starts_with("rk_test_"));
    emit sessionChanged();
    QString body = form({{u"amount"_s, QString::number(total)},
                         {u"currency"_s, charge.value(u"currency"_s).toString()},
                         {u"allowed_payment_method_types[]"_s, u"card_present"_s},
                         {u"capture_method"_s, hold ? u"manual"_s : u"automatic"_s},
                         {u"description"_s, charge.value(u"description"_s).toString()},
                         {u"metadata[viewtouch_check]"_s, charge.value(u"checkId"_s).toString()}});
    if (hold)
        body += u'&' + form({{u"payment_method_options[card_present][request_incremental_authorization_support]"_s, u"true"_s}});
    stripe(u"POST"_s, u"/v1/payment_intents"_s, body, [this, reader, hold](const QJsonObject &pi, const QString &error) {
        if (!error.isEmpty() || counter_.isEmpty())
            return counterDone(error.isEmpty() ? QString() : tr("The card payment couldn't start: %1").arg(error));
        const QString id = pi.value(u"id").toString();
        counter_.insert(u"paymentIntent"_s, id);
        // The tip on the reader's screen, when that's where it's asked.
        const QString skipTip = s_->settings.cardTipOn == "reader" && !hold ? u"false"_s : u"true"_s;
        // A credit card surcharge: the card is read first (credit or debit?),
        // then charged (confirmCounter); else read and charged in one go.
        const bool twoSteps = counter_.value(u"surchargeCents"_s).toLongLong() > 0 && !hold;
        counter_.insert(u"action"_s, twoSteps ? u"collect_payment_method"_s : u"process_payment_intent"_s);
        const QString config = twoSteps ? u"collect_config"_s : u"process_config"_s;
        stripe(u"POST"_s, u"/v1/terminal/readers/%1/%2"_s.arg(reader, counter_.value(u"action"_s).toString()),
               form({{u"payment_intent"_s, id}, {config + u"[skip_tipping]"_s, skipTip},
                     {config + u"[enable_customer_cancellation]"_s, u"true"_s}}),
               [this, id](const QJsonObject &, const QString &error) {
            if (!error.isEmpty()) {
                stripe(u"POST"_s, u"/v1/payment_intents/%1/cancel"_s.arg(id), {}, [](const QJsonObject &, const QString &) {});
                return counterDone(tr("The card reader didn't take it: %1").arg(error));
            }
            counter_.insert(u"status"_s, u"waiting"_s);
            counterPolls_ = 0;
            connect(&counterPoll_, &QTimer::timeout, this, &PosService::pollCounter, Qt::UniqueConnection);
            counterPoll_.start(kCounterPollMs);
            emit sessionChanged();
        });
    });
    return true;
}

void PosService::pollCounter()
{
    if (counter_.value(u"status"_s).toString() != u"waiting" || counterAsking_)
        return;
    if (++counterPolls_ > kCounterGiveUpPolls) {
        counterPoll_.stop();
        emit notice(tr("No answer from the card reader: check it, then Cancel."));
        if (counterHeir_)
            deleteLater();
        return;
    }
    counterAsking_ = true;
    const QString reader = counter_.value(u"reader"_s).toString();
    const QString pi = counter_.value(u"paymentIntent"_s).toString();
    stripe(u"GET"_s, u"/v1/terminal/readers/%1"_s.arg(reader), {}, [this, pi](const QJsonObject &r, const QString &error) {
        counterAsking_ = false;
        if (!error.isEmpty() || counter_.value(u"paymentIntent"_s) != pi)
            return;   // asked again in a moment
        const QJsonObject action = r.value(u"action").toObject();
        const QString type = counter_.value(u"action"_s).toString();
        if (action.value(u"type").toString() != type
            || action.value(type).toObject().value(u"payment_intent").toString() != pi)
            return;
        const QString status = action.value(u"status").toString();
        // Read: the card is on the action while it's still "in_progress" (Stripe
        // waits for the confirm), so it's charged once it's there.
        const QJsonValue method = action.value(type).toObject().value(u"payment_method");
        if (type == u"collect_payment_method" && status != u"failed"
            && ((method.isObject() && !method.toObject().isEmpty()) || (method.isString() && !method.toString().isEmpty())))
            return confirmCounter(pi, method);
        if (type == u"collect_payment_method" && status == u"succeeded")
            return;   // (no card on it yet: asked again in a moment)
        if (status == u"succeeded")
            return counterPaid(pi);
        if (status != u"failed")
            return;
        // A lost connection may still have been paid: Stripe knows.
        if (action.value(u"failure_code").toString() == u"connection_error")
            return counterPaid(pi);
        const QString why = action.value(u"failure_message").toString();
        stripe(u"POST"_s, u"/v1/payment_intents/%1/cancel"_s.arg(pi), {}, [](const QJsonObject &, const QString &) {});
        counterDone(action.value(u"failure_code").toString() == u"customer_canceled"
                        ? tr("The guest canceled on the card reader.")
                        : tr("Card declined: %1").arg(why.isEmpty() ? tr("try another card") : why));
    });
}

// The card on the reader beside the register is read, not charged: a
// credit card pays the surcharge (the amount grows, the register says so),
// debit and prepaid don't; then it's charged.
void PosService::confirmCounter(const QString &pi, const QJsonValue &paymentMethod)
{
    counterPoll_.stop();
    counter_.insert(u"status"_s, u"confirming"_s);
    const auto charge = [this, pi](qint64 surcharge, const QString &funding) {
        if (counter_.value(u"paymentIntent"_s) != pi)
            return;
        counter_.insert(u"funding"_s, funding);
        counter_.insert(u"surchargePaid"_s, surcharge);
        const QString reader = counter_.value(u"reader"_s).toString();
        stripe(u"POST"_s, u"/v1/terminal/readers/%1/confirm_payment_intent"_s.arg(reader), form({{u"payment_intent"_s, pi}}),
               [this, pi](const QJsonObject &, const QString &error) {
            if (counter_.value(u"paymentIntent"_s) != pi)
                return;
            if (!error.isEmpty()) {
                stripe(u"POST"_s, u"/v1/payment_intents/%1/cancel"_s.arg(pi), {}, [](const QJsonObject &, const QString &) {});
                return counterDone(tr("The card reader didn't take it: %1").arg(error));
            }
            counter_.insert(u"action"_s, u"confirm_payment_intent"_s);
            counter_.insert(u"status"_s, u"waiting"_s);
            counterPolls_ = 0;
            counterPoll_.start(kCounterPollMs);
        });
    };
    const auto decide = [this, pi, charge](const QJsonObject &method) {
        const QString funding = method.value(u"card_present").toObject().value(u"funding").toString();
        const qint64 surcharge = counter_.value(u"surchargeCents"_s).toLongLong();
        if (funding != u"credit" || surcharge <= 0)
            return charge(0, funding);
        const qint64 total = counter_.value(u"amountCents"_s).toLongLong() + counter_.value(u"tipCents"_s).toLongLong() + surcharge;
        emit notice(tr("Credit card: %1 surcharge added.").arg(format(Money::fromCents(surcharge))));
        stripe(u"POST"_s, u"/v1/payment_intents/%1"_s.arg(pi), form({{u"amount"_s, QString::number(total)}}),
               [this, charge, surcharge, funding](const QJsonObject &, const QString &error) {
            if (!error.isEmpty()) {   // charged as it was: the surcharge isn't worth a lost sale
                emit notice(tr("The surcharge couldn't be added (%1): charged without it.").arg(error));
                return charge(0, funding);
            }
            charge(surcharge, funding);
        });
    };
    if (paymentMethod.isObject())
        return decide(paymentMethod.toObject());
    stripe(u"GET"_s, u"/v1/payment_methods/%1"_s.arg(paymentMethod.toString()), {},
           [decide](const QJsonObject &method, const QString &) { decide(method); });
}

void PosService::counterPaid(const QString &pi)
{
    counterPoll_.stop();
    stripe(u"GET"_s, u"/v1/payment_intents/%1"_s.arg(pi), u"expand[]=latest_charge"_s,
           [this, pi](const QJsonObject &intent, const QString &error) {
        if (counter_.value(u"paymentIntent"_s) != pi)
            return;
        const QString status = intent.value(u"status").toString();
        if (!error.isEmpty() || (status != u"succeeded" && status != u"requires_capture" && status != u"processing")) {
            stripe(u"POST"_s, u"/v1/payment_intents/%1/cancel"_s.arg(pi), {}, [](const QJsonObject &, const QString &) {});
            return counterDone(error.isEmpty() ? tr("The card didn't go through.") : tr("Stripe: %1").arg(error));
        }
        const QJsonObject card = intent.value(u"latest_charge").toObject().value(u"payment_method_details").toObject()
                                     .value(u"card_present").toObject();
        const qint64 readerTip = intent.value(u"amount_details").toObject().value(u"tip").toObject().value(u"amount").toInteger();
        if (counter_.value(u"hold"_s).toBool()) {   // set aside, not charged
            const bool held = status == u"requires_capture" && addCardHold({{u"reference"_s, pi}, {u"processor"_s, u"stripe"_s},
                                                                             {u"brand"_s, card.value(u"brand").toString()},
                                                                             {u"last4"_s, card.value(u"last4").toString()},
                                                                             {u"amountCents"_s, intent.value(u"amount").toInteger()},
                                                                             {u"checkId"_s, counter_.value(u"checkId"_s)}});
            return counterDone(held ? QString() : tr("The card wasn't held: take a payment when the tab closes."));
        }
        QVariantMap paid{{u"reference"_s, pi}, {u"brand"_s, card.value(u"brand").toString()},
                         {u"last4"_s, card.value(u"last4").toString()},
                         {u"amountCents"_s, intent.value(u"amount").toInteger()},
                         {u"tipCents"_s, counter_.value(u"tipCents"_s).toLongLong() + readerTip},
                         {u"checkId"_s, counter_.value(u"checkId"_s)}, {u"tenderId"_s, counter_.value(u"tenderId"_s)},
                         {u"processor"_s, u"stripe"_s},
                         {u"funding"_s, card.value(u"funding").toString().isEmpty() ? counter_.value(u"funding"_s).toString()
                                                                                     : card.value(u"funding").toString()},
                         {u"surchargeCents"_s, counter_.value(u"surchargePaid"_s).toLongLong()}};
        // On the check even if the register logged out meanwhile: the money was taken.
        const bool ok = addCardPayment(paid);
        if (ok)
            closeForGuest();
        counterDone(ok ? QString() : tr("The card was approved (%1) but isn't on the check: add it by hand or refund it in Stripe.").arg(pi));
    });
}

bool PosService::cancelCounterCharge()
{
    if (counter_.isEmpty())
        return true;
    const QString reader = counter_.value(u"reader"_s).toString();
    const QString pi = counter_.value(u"paymentIntent"_s).toString();
    if (pi.isEmpty()) {   // not on the reader yet
        counterDone(tr("Card payment canceled."));
        return true;
    }
    stripe(u"POST"_s, u"/v1/terminal/readers/%1/cancel_action"_s.arg(reader), {},
           [this, pi](const QJsonObject &, const QString &error) {
        if (!error.isEmpty() && error.contains(u"busy"_s, Qt::CaseInsensitive)) {
            emit notice(tr("The card is being read: wait a moment."));
            return;
        }
        stripe(u"POST"_s, u"/v1/payment_intents/%1/cancel"_s.arg(pi), {}, [](const QJsonObject &, const QString &) {});
        counterDone(tr("Card payment canceled."));
    });
    return true;
}

bool PosService::presentTestCard(const QString &card)
{
    if (counter_.value(u"status"_s).toString() != u"waiting" || !counter_.value(u"test"_s).toBool())
        return fail(tr("Test cards are for Stripe test mode, while the reader waits."));
    const QString reader = counter_.value(u"reader"_s).toString();
    // Stripe's test cards: a Visa credit card, a Visa debit card, one declined.
    const QString number = card == u"declined" ? u"4000000000000002"_s
                         : card == u"debit"    ? u"4000056655665556"_s
                                               : u"4242424242424242"_s;
    stripe(u"POST"_s, u"/v1/test_helpers/terminal/readers/%1/present_payment_method"_s.arg(reader),
           form({{u"type"_s, u"card_present"_s}, {u"card_present[number]"_s, number}}),
           [this](const QJsonObject &, const QString &error) {
        if (!error.isEmpty())
            emit notice(tr("Stripe: %1").arg(error));
    });
    return true;
}

// --- pairing countertop readers ----------------------------------------------------

void PosService::pairCounterReader(const QVariantMap &record)
{
    const QString code = record.value(u"code"_s).toString().trimmed();
    const QString label = record.value(u"label"_s).toString().trimmed();
    const auto paired = [this, label](const QJsonObject &reader, const QString &error) {
        if (!error.isEmpty()) {
            emit notice(tr("The reader didn't pair: %1").arg(error));
            return;
        }
        PosSettings::StripeReader r{ss(reader.value(u"id").toString()), ss(reader.value(u"label").toString(label)),
                                    ss(reader.value(u"device_type").toString())};
        std::erase_if(s_->settings.stripeReaders, [&](const PosSettings::StripeReader &x) { return x.id == r.id; });
        s_->settings.stripeReaders.push_back(r);
        settingsChanged();
        emit s_->adminChanged();
        emit notice(tr("Card reader paired: %1. Choose it for a screen in Terminals.").arg(qs(r.label)));
    };
    const auto registerAt = [this, code, label, paired](const QString &location) {
        stripe(u"POST"_s, u"/v1/terminal/readers"_s,
               form({{u"registration_code"_s, code}, {u"label"_s, label.isEmpty() ? code : label},
                     {u"location"_s, location}}),
               paired);
    };
    if (!s_->settings.stripeLocation.empty())
        return registerAt(qs(s_->settings.stripeLocation));
    // Readers belong to a Stripe location (the store's address): Stripe's
    // first one, or a new one from the address given.
    stripe(u"GET"_s, u"/v1/terminal/locations"_s, u"limit=1"_s,
           [this, record, registerAt](const QJsonObject &list, const QString &error) {
        if (!error.isEmpty()) {
            emit notice(tr("The reader didn't pair: %1").arg(error));
            return;
        }
        const QString found = list.value(u"data").toArray().first().toObject().value(u"id").toString();
        const auto use = [this, registerAt](const QString &id) {
            s_->settings.stripeLocation = ss(id);
            settingsChanged();
            registerAt(id);
        };
        if (!found.isEmpty())
            return use(found);
        const auto text = [&](const char16_t *k) { return record.value(QString::fromUtf16(k)).toString().trimmed(); };
        if (text(u"line1").isEmpty() || text(u"city").isEmpty() || text(u"country").isEmpty()) {
            emit notice(tr("Stripe needs the store's address once: fill in Street, City, State, ZIP and Country."));
            return;
        }
        stripe(u"POST"_s, u"/v1/terminal/locations"_s,
               form({{u"display_name"_s, qs(s_->settings.storeName)}, {u"address[line1]"_s, text(u"line1")},
                     {u"address[city]"_s, text(u"city")}, {u"address[state]"_s, text(u"state")},
                     {u"address[postal_code]"_s, text(u"postalCode")}, {u"address[country]"_s, text(u"country").toUpper()}}),
               [this, use](const QJsonObject &location, const QString &error) {
            if (!error.isEmpty()) {
                emit notice(tr("Stripe didn't take the address: %1").arg(error));
                return;
            }
            use(location.value(u"id").toString());
        });
    });
}

// --- the handheld in the guest's hands ---------------------------------------------------

bool PosService::handToGuest()
{
    if (!require(perm::Settle, tr("Handing the check to the guest")))
        return false;
    const Check *c = currentCheck();
    if (!c)
        return fail(tr("No check is open."));
    if (c->totals(s_->settings.tax).balance.cents() <= 0)
        return fail(tr("Nothing is left to pay on this check."));
    guestHolds_ = c->id;
    if (!(tipChoice_.asked && tipChoice_.checkId == c->id && tipChoice_.chosen))
        askForTip();
    emit checkChanged();
    return true;
}

bool PosService::setNewScreens(bool on)
{
    if (!require(perm::Manager, tr("Changing the store's screens")))
        return false;
    const std::string was = s_->settings.style;
    if (on == (was == "touch"))
        return true;
    const std::string to = on ? std::string("touch") : (s_->settings.styleBefore.empty() ? std::string("modern") : s_->settings.styleBefore);
    if (on)
        s_->settings.styleBefore = was;
    // As Store Settings -> Screens -> Style does it: saved, every screen told.
    if (!adminSave(u"store"_s, -1, {{u"style"_s, qs(to)}})) {
        s_->settings.styleBefore = on ? std::string() : s_->settings.styleBefore;
        return false;
    }
    emit notice(on ? tr("The new screens are on. Leave the New Screens (Manager) goes back.") : tr("Back to the screens you had."));
    return true;
}

void PosService::closeForGuest()
{
    const Check *c = currentCheck();
    if (guestHolds_ == 0 || !c || c->id != guestHolds_ || c->totals(s_->settings.tax).balance.cents() > 0)
        return;
    closeCheck();
}

bool PosService::backFromGuest(const QString &pin)
{
    if (guestHolds_ == 0)
        return true;
    const Employee *e = employeeByPin(pin);
    const Employee *me = user();
    if (!e || !e->active || !(me && e->id == me->id) && !e->can(perm::Manager))
        return fail(pinRefused(tr("Their own PIN, or a manager's, takes the screen back.")));
    guestHolds_ = 0;
    signatureAsk_ = {};
    emit checkChanged();
    return true;
}

} // namespace vt::app
