#include <catch2/catch_test_macros.hpp>

#include "app/pos_json.hh"
#include "layout/layout.hh"
#include "qt_catch.hh"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTemporaryDir>

#include <algorithm>

using namespace Qt::StringLiterals;
using namespace vt::layout;

namespace {

QJsonObject jsonOf(const char *text)
{
    return QJsonDocument::fromJson(QByteArray(text)).object();
}

Zone button(const QString &id, QRect r = {10, 10, 100, 60})
{
    Zone z;
    z.id = id;
    z.label = id;
    z.rect = r;
    return z;
}

Page makePage(const QString &id, const QString &templateId = {})
{
    Page p;
    p.id = id;
    p.name = id;
    p.templateId = templateId;
    return p;
}

// base <- order <- items ; login stands alone
Layout sampleLayout()
{
    Layout l;
    l.theme.style.normal = jsonOf(R"({"fill":"#111","fontSize":30,"frame":"raised"})");
    l.theme.style.selected = jsonOf(R"({"fill":"#00f"})");
    l.theme.kinds.insert(u"label"_s, Style{jsonOf(R"({"frame":"none"})"), {}, {}, {}});

    Page base = makePage(u"base"_s);
    base.kind = u"template"_s;
    base.style.normal = jsonOf(R"({"fontSize":24})");
    base.background = jsonOf(R"({"fill":"#222","texture":"sand"})");
    base.zones = {button(u"b1"_s)};

    Page order = makePage(u"order"_s, u"base"_s);
    order.kind = u"template"_s;
    order.zones = {button(u"o1"_s)};

    Page items = makePage(u"items"_s, u"order"_s);
    items.kind = u"items"_s;
    items.background = jsonOf(R"({"fill":"#333"})");
    Zone top = button(u"top"_s);
    top.z = 5;
    Zone i1 = button(u"i1"_s);
    i1.style.normal = jsonOf(R"({"fill":"#f00"})");
    items.zones = {top, i1};

    Page login = makePage(u"login"_s);
    login.role = u"login"_s;
    login.zones = {button(u"go"_s)};

    l.pages = {base, order, items, login};
    return l;
}

} // namespace

TEST_CASE("Zone JSON round-trips, keeping unknown keys", "[layout]")
{
    const QJsonObject in = jsonOf(R"({
        "id": "z1", "kind": "button", "label": "Send", "rect": {"x": 8, "y": 16, "w": 200, "h": 80},
        "z": 2, "shape": "hexagon", "behavior": "double", "hotkey": "s", "group": "g",
        "style": {"normal": {"fill": "#0a0", "futureKey": 1}, "hover": {"fill": "#fff"}},
        "actions": [{"type": "command", "name": "sendOrder"}, {"type": "futureAction", "x": 1}],
        "props": {"columns": 3},
        "futureField": {"nested": true}
    })");

    const Zone z = Zone::fromJson(in);
    CHECK(z.id == u"z1"_s);
    CHECK(z.rect == QRect(8, 16, 200, 80));
    CHECK(z.shape == u"hexagon"_s);
    CHECK(z.actions.size() == 2);
    CHECK(z.actions[0].type() == u"command"_s);
    CHECK(z.extra.contains(u"futureField"_s));
    CHECK(z.style.extra.contains(u"hover"_s));

    CHECK(z.toJson() == in);
    CHECK(Zone::fromJson(z.toJson()) == z);
}

TEST_CASE("Zone defaults are applied and omitted on write", "[layout]")
{
    const Zone z = Zone::fromJson(jsonOf(R"({"id":"a","rect":{"x":0,"y":0,"w":50,"h":50}})"));
    CHECK(z.kind == u"button"_s);
    CHECK(z.shape == u"rect"_s);
    CHECK(z.behavior == u"blink"_s);
    CHECK(z.enabled);

    const QJsonObject out = z.toJson();
    CHECK_FALSE(out.contains(u"enabled"_s));
    CHECK_FALSE(out.contains(u"actions"_s));
    CHECK_FALSE(out.contains(u"style"_s));
}

TEST_CASE("Layout JSON and directory round-trip", "[layout]")
{
    Layout l = sampleLayout();
    l.pages[0].extra.insert(u"futurePageField"_s, 42);

    auto fromJson = Layout::fromJson(l.toJson());
    REQUIRE(fromJson);
    CHECK(*fromJson == l);

    QTemporaryDir dir;
    REQUIRE(dir.isValid());
    QStringList errors;
    REQUIRE(l.saveDirectory(dir.path(), &errors));
    CHECK(errors.isEmpty());
    auto loaded = Layout::loadDirectory(dir.path(), &errors);
    REQUIRE(loaded);
    CHECK(errors.isEmpty());
    // Directory order is by file name, so compare page by page.
    CHECK(loaded->theme == l.theme);
    REQUIRE(loaded->pages.size() == l.pages.size());
    for (const Page &p : l.pages) {
        REQUIRE(loaded->page(p.id));
        CHECK(*loaded->page(p.id) == p);
    }

    // Removing a page removes its file on the next save.
    l.pages.removeLast();
    REQUIRE(l.saveDirectory(dir.path(), &errors));
    CHECK(Layout::loadDirectory(dir.path())->pages.size() == l.pages.size());
}

TEST_CASE("Layout rejects a newer schema version", "[layout]")
{
    QJsonObject o = sampleLayout().toJson();
    o.insert(u"schemaVersion"_s, Layout::SchemaVersion + 1);
    QStringList errors;
    CHECK_FALSE(Layout::fromJson(o, &errors));
    CHECK(errors.size() == 1);
}

TEST_CASE("Template chain and effective zones", "[layout]")
{
    const Layout l = sampleLayout();

    const auto chain = l.templateChain(u"items"_s);
    REQUIRE(chain.size() == 3);
    CHECK(chain[0]->id == u"items"_s);
    CHECK(chain[2]->id == u"base"_s);

    const auto zones = l.effectiveZones(u"items"_s);
    REQUIRE(zones.size() == 4);
    // deepest template first, own zones last, own zones sorted by z
    CHECK(zones[0].zone->id == u"b1"_s);
    CHECK(zones[0].inherited);
    CHECK(zones[1].zone->id == u"o1"_s);
    CHECK(zones[2].zone->id == u"i1"_s);
    CHECK_FALSE(zones[2].inherited);
    CHECK(zones[3].zone->id == u"top"_s);
}

TEST_CASE("Template cycles terminate and are reported", "[layout]")
{
    Layout l = sampleLayout();
    l.page(u"base"_s)->templateId = u"items"_s;   // items -> order -> base -> items

    CHECK(l.templateChain(u"items"_s).size() == 3);
    CHECK(l.effectiveZones(u"items"_s).size() == 4);

    const QStringList issues = l.validate();
    CHECK(issues.filter(u"loops"_s).size() == 3);
}

TEST_CASE("Style resolves zone -> page chain -> theme kind -> theme", "[layout]")
{
    const Layout l = sampleLayout();
    const Page &items = *l.page(u"items"_s);
    const Zone &i1 = *items.zone(u"i1"_s);
    const Zone &top = *items.zone(u"top"_s);

    const QJsonObject n = l.resolveStyle(i1, u"items"_s, ZoneState::Normal);
    CHECK(n.value(u"fill").toString() == u"#f00"_s);     // zone
    CHECK(n.value(u"fontSize").toInt() == 24);          // template 'base'
    CHECK(n.value(u"frame").toString() == u"raised"_s); // theme

    // Selected: theme's selected fill beats the zone's normal fill,
    // everything else falls back to the resolved normal state.
    const QJsonObject s = l.resolveStyle(top, u"items"_s, ZoneState::Selected);
    CHECK(s.value(u"fill").toString() == u"#00f"_s);
    CHECK(s.value(u"fontSize").toInt() == 24);

    Zone label = top;
    label.kind = u"label"_s;
    CHECK(l.resolveStyle(label, u"items"_s, ZoneState::Normal).value(u"frame").toString() == u"none"_s);

    // Same zone seen on a page outside the chain uses only theme defaults.
    CHECK(l.resolveStyle(top, u"login"_s, ZoneState::Normal).value(u"fontSize").toInt() == 30);
}

TEST_CASE("Background inherits through templates", "[layout]")
{
    const Layout l = sampleLayout();
    const QJsonObject bg = l.resolveBackground(u"items"_s);
    CHECK(bg.value(u"fill").toString() == u"#333"_s);
    CHECK(bg.value(u"texture").toString() == u"sand"_s);
}

TEST_CASE("Validation reports broken references", "[layout]")
{
    Layout l = sampleLayout();
    CHECK(l.validate().isEmpty());

    Zone bad = button(u"bad"_s);
    bad.actions = {Action{jsonOf(R"({"type":"jump","page":"nowhere"})")},
                   Action{jsonOf(R"({"type":"jump","mode":"sideways"})")},
                   Action{jsonOf(R"({"type":"addItem","item":"X","modifierSequence":["ghost"]})")}};
    Zone offCanvas = button(u"off"_s, {1900, 1000, 100, 100});
    Zone dup = button(u"go"_s);
    l.page(u"login"_s)->zones.append({bad, offCanvas, dup});
    l.page(u"order"_s)->templateId = u"missing"_s;

    const QStringList issues = l.validate();
    CHECK(issues.filter(u"jump target does not resolve"_s).size() == 1);
    CHECK(issues.filter(u"unknown jump mode"_s).size() == 1);
    CHECK(issues.filter(u"modifier page 'ghost'"_s).size() == 1);
    CHECK(issues.filter(u"outside the"_s).size() == 1);
    CHECK(issues.filter(u"duplicate zone id"_s).size() == 1);
    CHECK(issues.filter(u"template 'missing'"_s).size() == 1);

    l.page(u"login"_s)->role.clear();
    CHECK(l.validate().filter(u"required role 'login'"_s).size() == 1);
}

TEST_CASE("An old tableMap floor plan loads as separate table zones", "[layout][tables]")
{
    const QJsonObject json{
        {u"id"_s, u"floor"_s}, {u"name"_s, u"Floor"_s}, {u"kind"_s, u"tables"_s},
        {u"zones"_s, QJsonArray{
            QJsonObject{{u"id"_s, u"title"_s}, {u"kind"_s, u"label"_s}, {u"rect"_s, QJsonObject{{u"x"_s, 0}, {u"y"_s, 0}, {u"w"_s, 100}, {u"h"_s, 50}}}},
            QJsonObject{{u"id"_s, u"map"_s}, {u"kind"_s, u"tableMap"_s}, {u"z"_s, 2},
                        {u"rect"_s, QJsonObject{{u"x"_s, 16}, {u"y"_s, 16}, {u"w"_s, 1400}, {u"h"_s, 1000}}},
                        {u"props"_s, QJsonObject{{u"tables"_s, QJsonArray{
                            QJsonObject{{u"label"_s, u"T1"_s}, {u"x"_s, 80}, {u"y"_s, 80}, {u"w"_s, 200}, {u"h"_s, 200},
                                        {u"shape"_s, u"circle"_s}, {u"seats"_s, 2}},
                            QJsonObject{{u"label"_s, u"Bar 1"_s}, {u"x"_s, 80}, {u"y"_s, 760}, {u"w"_s, 240}, {u"h"_s, 160}}}}}}},
            QJsonObject{{u"id"_s, u"after"_s}, {u"kind"_s, u"button"_s}, {u"rect"_s, QJsonObject{{u"x"_s, 1500}, {u"y"_s, 0}, {u"w"_s, 100}, {u"h"_s, 50}}}},
        }},
    };
    const Page p = Page::fromJson(json);
    REQUIRE(p.zones.size() == 4);   // the map became two tables, in its place
    CHECK(p.zones[0].id == u"title"_s);
    const Zone &t1 = p.zones[1];
    CHECK(t1.kind == u"table"_s);
    CHECK(t1.id == u"table-t1"_s);
    CHECK(t1.label == u"T1"_s);
    CHECK(t1.rect == QRect(96, 96, 200, 200));
    CHECK(t1.shape == u"circle"_s);
    CHECK(t1.z == 2);
    CHECK(t1.props.value(u"seats"_s).toInt() == 2);
    CHECK(p.zones[2].id == u"table-bar-1"_s);
    CHECK(p.zones[2].rect == QRect(96, 776, 240, 160));
    CHECK_FALSE(p.zones[2].props.contains(u"seats"_s));
    CHECK(p.zones[3].id == u"after"_s);
}

TEST_CASE("Starter pages: new ones added, unedited ones updated, edits kept", "[layout][upgrade]")
{
    auto makePage = [](const QString &id, const QString &label) {
        Page p;
        p.id = id;
        p.name = id;
        Zone z;
        z.id = u"b"_s;
        z.label = label;
        z.rect = QRect(0, 0, 100, 100);
        p.zones.append(z);
        return p;
    };
    // What an older version installed: manager, tables, extra.
    Layout saved;
    saved.pages = {makePage(u"manager"_s, u"v1"_s), makePage(u"tables"_s, u"v1"_s), makePage(u"legacy"_s, u"v1"_s)};
    QHash<QString, QString> installed{{u"manager"_s, Layout::fingerprint(saved.pages[0])},
                                      {u"tables"_s, Layout::fingerprint(saved.pages[1])}};
    saved.pages[1].zones[0].label = u"my floor"_s;   // the store edited its tables page

    // The new version: all three changed, plus two new pages; "gone" was deleted here on purpose.
    Layout starter;
    starter.pages = {makePage(u"manager"_s, u"v2"_s), makePage(u"tables"_s, u"v2"_s), makePage(u"legacy"_s, u"v2"_s),
                     makePage(u"tables-phone"_s, u"v2"_s), makePage(u"gone"_s, u"v2"_s)};
    const QStringList seen{u"manager"_s, u"tables"_s, u"legacy"_s, u"gone"_s};

    const auto update = saved.updateFromStarter(starter, seen, installed);
    CHECK(update.added == QStringList{u"tables-phone"_s});
    CHECK(update.updated == QStringList{u"manager"_s});
    CHECK(saved.page(u"manager"_s)->zones[0].label == u"v2"_s);         // never edited: updated
    CHECK(saved.page(u"tables"_s)->zones[0].label == u"my floor"_s);    // edited: kept
    CHECK(saved.page(u"legacy"_s)->zones[0].label == u"v1"_s);          // no fingerprint: left alone
    CHECK_FALSE(saved.page(u"gone"_s));                                  // deleted on purpose: stays gone
    CHECK(saved.page(u"tables-phone"_s));
    // Fingerprints to keep: the new versions where installed, the old one where edited.
    CHECK(update.installed.value(u"manager"_s) == Layout::fingerprint(*starter.page(u"manager"_s)));
    CHECK(update.installed.value(u"tables"_s) == installed.value(u"tables"_s));
    CHECK(update.installed.contains(u"tables-phone"_s));
    CHECK_FALSE(update.installed.contains(u"legacy"_s));

    // Running it again changes nothing.
    const auto again = saved.updateFromStarter(starter, seen + update.added, update.installed);
    CHECK(again.added.isEmpty());
    CHECK(again.updated.isEmpty());
}

TEST_CASE("Starter update: a new starter button joins a page the store edited", "[layout][starter]")
{
    QFile f(QStringLiteral(VTM_FIXTURE_DIR "/../check-options-2026-10.json"));   // before Tax Exempt
    REQUIRE(f.open(QIODevice::ReadOnly));
    const Page old = Page::fromJson(QJsonDocument::fromJson(f.readAll()).object());
    REQUIRE_FALSE(old.zone(u"tax-exempt"_s));
    const auto starter = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(starter);
    REQUIRE(starter->page(u"check-options"_s)->zone(u"tax-exempt"_s));

    Layout saved;
    saved.pages = {old};
    saved.pages[0].zones[1].label = u"Later"_s;   // edited here
    const QHash<QString, QString> installed{{u"check-options"_s, Layout::fingerprint(old)}};
    const auto update = saved.updateFromStarter(*starter, {u"check-options"_s}, installed);
    CHECK(update.buttonsAdded == QStringList{u"check-options#tax-exempt"_s});
    const Page &p = *saved.page(u"check-options"_s);
    const Zone *exempt = p.zone(u"tax-exempt"_s);
    REQUIRE(exempt);
    CHECK(p.zone(u"later"_s)->label == u"Later"_s);                      // their edit kept
    // Right after Customer…, in the same column, nothing overlapping, still in the same space.
    const Zone *customer = p.zone(u"customer"_s);
    CHECK(exempt->rect.x() == customer->rect.x());
    CHECK(exempt->rect.top() > customer->rect.bottom());
    CHECK(p.zone(u"gift-card"_s)->rect.top() > exempt->rect.bottom());
    CHECK(exempt->rect.height() >= 64);
    CHECK(p.zone(u"sold-out"_s)->rect.bottom() <= old.zone(u"sold-out"_s)->rect.bottom());
    for (const Zone &a : p.zones)
        for (const Zone &b : p.zones)
            if (&a != &b && a.id != u"allergies"_s && a.id != u"switch"_s)   // those two share a place on purpose
                CHECK_FALSE((a.rect.intersects(b.rect) && b.id != u"allergies"_s && b.id != u"switch"_s));

    // Once buttons are tracked, one the store took off stays off.
    Layout later;
    later.pages = {old};
    later.pages[0].zones[1].label = u"Later"_s;
    const auto again = later.updateFromStarter(*starter, {u"check-options"_s, u"check-options#tax-exempt"_s}, installed);
    CHECK(again.buttonsAdded.isEmpty());
    CHECK_FALSE(later.page(u"check-options"_s)->zone(u"tax-exempt"_s));
}

TEST_CASE("Starter update: retail's Manager button joins an order page the store edited", "[layout][starter]")
{
    const auto starter = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(starter);
    // The store's order page as it was before the button (and edited here).
    Page old = *starter->page(u"order-template"_s);
    old.zones.removeIf([](const Zone &z) { return z.id == u"flow-manager"_s; });
    const QHash<QString, QString> installed{{u"order-template"_s, Layout::fingerprint(old)}};
    for (Zone &z : old.zones)
        if (z.id == u"flow-pay"_s)
            z.label = u"Checkout"_s;   // edited here
    Layout saved;
    saved.pages = {old};
    // Even a store from before buttons were tracked gets it.
    const auto update = saved.updateFromStarter(*starter, {u"order-template"_s}, installed);
    CHECK(update.buttonsAdded == QStringList{u"order-template#flow-manager"_s});
    const Page &p = *saved.page(u"order-template"_s);
    const Zone *manager = p.zone(u"flow-manager"_s);
    REQUIRE(manager);
    // Where Send is (retail has no Send): the two never show on the same screen.
    CHECK(manager->rect == p.zone(u"flow-send"_s)->rect);
    CHECK(p.zone(u"flow-pay"_s)->label == u"Checkout"_s);
}

TEST_CASE("Store style: Modern and back to Classic, the store's own theme changes kept in each", "[layout][style]")
{
    auto l = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(l);
    QFile f(QStringLiteral(VTM_SEED_DIR "/themes/modern.json"));
    REQUIRE(f.open(QIODevice::ReadOnly));
    const Theme modern = Theme::fromJson(QJsonDocument::fromJson(f.readAll()).object());
    CHECK(Layout::styleOf(l->theme) == u"classic"_s);
    CHECK_FALSE(l->useStyle(u"classic"_s, modern));   // already

    // A button the page made raised, with a texture and its own font: Modern's look over it, its color kept.
    const Page *tables = l->page(u"tables"_s);
    REQUIRE(tables);
    Zone z;
    z.id = u"own"_s;
    z.kind = u"button"_s;
    z.style.normal = QJsonObject{{u"frame"_s, u"raised"_s}, {u"texture"_s, u"sand"_s}, {u"font"_s, u"DejaVu Sans"_s},
                                 {u"fill"_s, u"#aa3300"_s}, {u"shadow"_s, 6}};
    const QJsonObject classicLook = l->resolveStyle(z, u"tables"_s, ZoneState::Normal);
    CHECK(classicLook.value(u"frame"_s).toString() == u"raised"_s);
    CHECK(classicLook.value(u"texture"_s).toString() == u"sand"_s);

    // The store changed Classic's background before switching.
    l->theme.background.insert(u"fill"_s, u"#102030"_s);
    REQUIRE(l->useStyle(u"modern"_s, modern));
    CHECK(Layout::styleOf(l->theme) == u"modern"_s);
    const QJsonObject modernLook = l->resolveStyle(z, u"tables"_s, ZoneState::Normal);
    CHECK(modernLook.value(u"frame"_s).toString() == u"border"_s);   // raised -> border
    CHECK(modernLook.value(u"texture"_s).toString().isEmpty());
    CHECK(modernLook.value(u"font"_s).toString() == u"Inter"_s);
    CHECK(modernLook.value(u"shadow"_s).toInt() == 0);
    CHECK(modernLook.value(u"fill"_s).toString() == u"#aa3300"_s);   // colors are the page's
    Zone none = z;
    none.style.normal.insert(u"frame"_s, u"none"_s);
    CHECK(l->resolveStyle(none, u"tables"_s, ZoneState::Normal).value(u"frame"_s).toString() == u"none"_s);
    CHECK(l->resolveBackground(u"tables"_s).value(u"texture"_s).toString().isEmpty());   // no wood floor
    // A change to Modern's theme, then back to Classic: each as the store left it.
    l->theme.style.normal.insert(u"keyFill"_s, u"#222222"_s);

    // Saved and read back while Modern: still Modern, Classic waiting in it.
    const auto saved = Layout::fromJson(l->toJson());
    REQUIRE(saved);
    CHECK(Layout::styleOf(saved->theme) == u"modern"_s);
    *l = *saved;

    REQUIRE(l->useStyle(u"classic"_s, Theme{}));
    CHECK(Layout::styleOf(l->theme) == u"classic"_s);
    CHECK(l->theme.background.value(u"fill"_s).toString() == u"#102030"_s);
    CHECK(l->resolveStyle(z, u"tables"_s, ZoneState::Normal) == classicLook);
    REQUIRE(l->useStyle(u"modern"_s, Theme{}));   // its own, not the built-in one
    CHECK(l->theme.style.normal.value(u"keyFill"_s).toString() == u"#222222"_s);
}

TEST_CASE("Store style: New Screens puts the buttons where Modern does, and back to Classic as they were", "[layout][style]")
{
    auto l = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(l);
    auto m = *l;
    Theme builtIn;
    builtIn.extra.insert(u"styleId"_s, u"touch"_s);
    REQUIRE(l->useStyle(u"touch"_s, builtIn));
    REQUIRE(m.useStyle(u"modern"_s, Theme{}));
    CHECK(Layout::styleOf(l->theme) == u"touch"_s);
    CHECK(Layout::arrangedStyle(l->theme) == u"modern"_s);
    for (const Page &p : l->pages) {
        const Page *same = m.page(p.id);
        REQUIRE(same);
        INFO(p.id.toStdString());
        for (qsizetype i = 0; i < p.zones.size() && i < same->zones.size(); ++i)
            CHECK(p.zones[i].rect == same->zones[i].rect);
    }
    // Back to Classic: every button where it was.
    const auto classic = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(l->useStyle(u"classic"_s, Theme{}));
    for (const Page &p : l->pages) {
        const Page *was = classic->page(p.id);
        REQUIRE(was);
        INFO(p.id.toStdString());
        for (qsizetype i = 0; i < p.zones.size() && i < was->zones.size(); ++i)
            CHECK(p.zones[i].rect == was->zones[i].rect);
    }
}

TEST_CASE("Store style: a style's own pages stand in, except for pages the store changed", "[layout][style]")
{
    auto starter = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(starter);
    REQUIRE(starter->page(u"tables"_s));
    REQUIRE(starter->page(u"settle"_s));
    Layout l = *starter;
    // New Screens' own versions of Tables and Pay.
    for (const QString &id : {u"tables"_s, u"settle"_s}) {
        Page v = makePage(id + u"-touch"_s);
        v.variantOf = id;
        v.inStyle = u"touch"_s;
        Zone z;
        z.id = u"new-look"_s;
        z.kind = u"button"_s;
        z.rect = QRect(0, 0, 200, 100);
        v.zones = {z};
        l.pages.append(v);
    }
    // The store moved a button on Pay; Tables is as installed.
    QHash<QString, QString> installed{{u"tables"_s, Layout::fingerprint(*starter->page(u"tables"_s))},
                                      {u"settle"_s, Layout::fingerprint(*starter->page(u"settle"_s))}};
    l.page(u"settle"_s)->zones[0].rect.translate(8, 8);

    CHECK(l.keepEditedPages(u"touch"_s, *starter, installed) == QStringList{u"settle"_s});
    const Layout shown = l.forStyle(u"touch"_s);
    CHECK(shown.page(u"tables"_s)->zone(u"new-look"_s));        // the new version stands in
    CHECK_FALSE(shown.page(u"settle"_s)->zone(u"new-look"_s));  // the store's own stays
    CHECK(shown.page(u"settle"_s)->zones.size() == starter->page(u"settle"_s)->zones.size());
    // In Modern, neither: the style's own pages are New Screens' only.
    const Layout modern = l.forStyle(u"modern"_s);
    CHECK_FALSE(modern.page(u"tables"_s)->zone(u"new-look"_s));
    CHECK_FALSE(modern.page(u"tables-touch"_s));
    // Saved and read back: still kept.
    const auto again = Layout::fromJson(l.toJson());
    REQUIRE(again);
    CHECK_FALSE(again->forStyle(u"touch"_s).page(u"settle"_s)->zone(u"new-look"_s));
    // A store from before installs were kept: compared with ViewTouch's own.
    Layout old = l;
    old.page(u"settle"_s)->extra.remove(u"keepOwn"_s);
    CHECK(old.keepEditedPages(u"touch"_s, *starter, {}) == QStringList{u"settle"_s});
}

TEST_CASE("Store style: New Screens is a style the store can save, and its theme comes with ViewTouch", "[layout][style]")
{
    CHECK(vt::app::settingsFromJson(QJsonObject{{u"style"_s, u"touch"_s}}).style == "touch");
    QFile f(QStringLiteral(VTM_SEED_DIR "/themes/touch.json"));
    REQUIRE(f.open(QIODevice::ReadOnly));
    const QJsonObject t = QJsonDocument::fromJson(f.readAll()).object();
    CHECK(t.value(u"styleId"_s).toString() == u"touch"_s);
    CHECK(t.value(u"palette"_s).toObject().contains(u"accent"_s));
}

TEST_CASE("Store style: a store that was in Legacy opens in Modern, Legacy's pages and theme left behind", "[layout][style]")
{
    auto l = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(l);
    const qsizetype starterPages = l->pages.size();
    // As an older ViewTouch left a store in Legacy: its own pages, its theme
    // in use and Classic's waiting.
    Page login = makePage(u"legacy-1"_s);
    login.inStyle = u"legacy"_s;
    login.variantOf = u"login"_s;
    l->pages.append(login);
    l->theme.extra.insert(u"styleId"_s, u"legacy"_s);
    l->theme.extra.insert(u"otherStyles"_s, QJsonObject{{u"classic"_s, QJsonObject{}}});
    l->theme.extra.insert(u"arranged"_s, u"classic"_s);

    REQUIRE(l->useStyle(u"modern"_s, Theme{}));
    CHECK(Layout::styleOf(l->theme) == u"modern"_s);
    CHECK(l->pages.size() == starterPages);
    CHECK_FALSE(l->page(u"legacy-1"_s));
    const QJsonObject others = l->theme.extra.value(u"otherStyles"_s).toObject();
    CHECK(others.contains(u"classic"_s));
    CHECK_FALSE(others.contains(u"legacy"_s));   // nothing to switch back to
}

TEST_CASE("Store style: Legacy, saved by an older ViewTouch or sent by an old screen, is read as Modern", "[layout][style]")
{
    CHECK(vt::app::settingsFromJson(QJsonObject{{u"style"_s, u"legacy"_s}}).style == "modern");
    CHECK(vt::app::settingsFromJson(QJsonObject{{u"style"_s, u"modern"_s}}).style == "modern");
    CHECK(vt::app::settingsFromJson(QJsonObject{{u"style"_s, u"classic"_s}}).style == "classic");
    CHECK(vt::app::settingsFromJson(QJsonObject{{u"style"_s, u"anything"_s}}).style == "classic");
}

TEST_CASE("Store style: the starter pages' buttons move to Modern's places and back; still never edited", "[layout][style]")
{
    auto l = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(l);
    const auto starter = *l;
    const Page *before = l->page(u"order-template"_s);
    REQUIRE(before);
    const QRect classicPay = before->zone(u"flow-pay"_s)->rect;
    const QString print = Layout::fingerprint(*before);
    // A page of the store's own: nowhere else to go.
    Page mine;
    mine.id = u"mine"_s;
    Zone z;
    z.id = u"b"_s;
    z.rect = QRect(10, 20, 30, 40);
    mine.zones.append(z);
    l->pages.append(mine);

    Theme modern;
    REQUIRE(l->useStyle(u"modern"_s, modern));
    const Page *now = l->page(u"order-template"_s);
    const QRect modernPay = now->zone(u"flow-pay"_s)->rect;
    CHECK(modernPay != classicPay);
    CHECK(modernPay == QRect(1672, 972, 232, 98));
    CHECK(Layout::fingerprint(*now) == print);   // only moved for the style: as installed
    CHECK(l->page(u"mine"_s)->zones.first().rect == QRect(10, 20, 30, 40));
    CHECK_FALSE(l->page(u"mine"_s)->extra.contains(u"styleRects"_s));

    // A newer version of the page comes while the store is on Modern: it
    // replaces this one (never edited) and is moved to Modern too.
    Layout newer = starter;
    Page &np = *std::ranges::find(newer.pages, u"order-template"_s, &Page::id);
    np.name = u"Order Template v2"_s;
    QStringList seen;
    for (const Page &p : starter.pages) {
        seen << p.id;
        for (const Zone &zz : p.zones)
            seen << p.id + u'#' + zz.id;
    }
    QHash<QString, QString> installed;
    for (const Page &p : starter.pages)
        installed.insert(p.id, Layout::fingerprint(p));
    const auto update = l->updateFromStarter(newer, seen, installed);
    REQUIRE(update.updated.contains(u"order-template"_s));
    l->arrangePages(update.updated);
    CHECK(l->page(u"order-template"_s)->name == u"Order Template v2"_s);
    CHECK(l->page(u"order-template"_s)->zone(u"flow-pay"_s)->rect == modernPay);

    // Moved by hand while Modern, then Classic: back where Classic had it; Modern keeps the move.
    for (Zone &zz : std::ranges::find(l->pages, u"order-template"_s, &Page::id)->zones)
        if (zz.id == u"flow-pay")
            zz.rect.translate(-8, 0);
    REQUIRE(l->useStyle(u"classic"_s, Theme{}));
    CHECK(l->page(u"order-template"_s)->zone(u"flow-pay"_s)->rect == classicPay);
    REQUIRE(l->useStyle(u"modern"_s, Theme{}));
    CHECK(l->page(u"order-template"_s)->zone(u"flow-pay"_s)->rect == modernPay.translated(-8, 0));
}

TEST_CASE("Store style: a newer built-in theme replaces an unchanged one, never one the store changed", "[layout][style]")
{
    Layout l;
    Theme v1;
    v1.name = u"Modern"_s;
    v1.style.normal.insert(u"radius"_s, 12);
    REQUIRE(l.useStyle(u"modern"_s, v1));
    Theme v2 = v1;
    v2.style.normal.insert(u"radius"_s, 10);
    CHECK_FALSE(l.refreshStyle(v1));   // the same
    REQUIRE(l.refreshStyle(v2));
    CHECK(l.theme.style.normal.value(u"radius"_s).toInt() == 10);
    CHECK(Layout::styleOf(l.theme) == u"modern"_s);
    CHECK(l.theme.extra.contains(u"otherStyles"_s));   // Classic still waiting
    // The store's own change: kept from then on.
    l.theme.style.normal.insert(u"fill"_s, u"#123456"_s);
    Theme v3 = v2;
    v3.style.normal.insert(u"radius"_s, 8);
    CHECK_FALSE(l.refreshStyle(v3));
    CHECK(l.theme.style.normal.value(u"fill"_s).toString() == u"#123456"_s);
}

TEST_CASE("Store style: the phone order frame's menu area moves with its buttons", "[layout][style]")
{
    auto l = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(l);
    const QRect classic = l->page(u"order-template-phone"_s)->contentArea;
    REQUIRE(l->useStyle(u"modern"_s, Theme{}));
    CHECK(l->page(u"order-template-phone"_s)->contentArea == QRect(16, 926, 1048, 1066));
    CHECK(l->page(u"order-template-phone"_s)->zone(u"order-list"_s)->rect.height() == 760);   // the check shows its lines
    REQUIRE(l->useStyle(u"classic"_s, Theme{}));
    CHECK(l->page(u"order-template-phone"_s)->contentArea == classic);
}

TEST_CASE("Store style: switching keeps places only for the buttons that move; older switched pages still unedited", "[layout][style]")
{
    auto l = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(l);
    const Page starter = *l->page(u"tables"_s);
    const QStringList moved = starter.extra.value(u"styleRects").toObject().value(u"modern").toObject().keys();
    REQUIRE(l->useStyle(u"modern"_s, Theme{}));
    REQUIRE(l->useStyle(u"classic"_s, Theme{}));
    REQUIRE(l->useStyle(u"modern"_s, Theme{}));
    const Page &now = *l->page(u"tables"_s);
    CHECK(now.extra.value(u"styleRects").toObject().value(u"classic").toObject().keys() == moved);   // no walls, no tables
    CHECK(Layout::fingerprint(now) == Layout::fingerprint(starter));

    // Switched by the first Modern build: every button's Classic place kept.
    Page older = now;
    QJsonObject all;
    for (const Zone &z : starter.zones)
        all.insert(z.id, QJsonObject{{u"x"_s, z.rect.x()}, {u"y"_s, z.rect.y()}, {u"w"_s, z.rect.width()}, {u"h"_s, z.rect.height()}});
    older.extra.insert(u"styleRects"_s, QJsonObject{{u"classic"_s, all}});
    CHECK(Layout::fingerprint(older) == Layout::fingerprint(starter));   // still as installed
}

TEST_CASE("Starter pages: one taken for edited only for a starter button it missed is the starter again", "[layout][starter]")
{
    auto l = Layout::loadDirectory(QStringLiteral(VTM_SEED_DIR));
    REQUIRE(l);
    const Layout v2 = *l;   // the newer version: tables has its color key
    REQUIRE(v2.page(u"tables"_s)->zone(u"table-key"_s));
    // The store's copy, in Modern (as on the AIO): as v2 but without the key,
    // its install record an older version's.
    REQUIRE(l->useStyle(u"modern"_s, Theme{}));
    Page &mine = *std::ranges::find(l->pages, u"tables"_s, &Page::id);
    mine.zones.removeIf([](const Zone &z) { return z.id == u"table-key"; });
    QStringList seen;
    for (const Page &p : v2.pages) {
        seen << p.id;
        for (const Zone &z : p.zones)
            if (z.id != u"table-key")
                seen << p.id + u'#' + z.id;
    }
    QHash<QString, QString> installed;
    for (const Page &p : v2.pages)
        installed.insert(p.id, Layout::fingerprint(p));
    installed.insert(u"tables"_s, u"an older version"_s);
    auto update = l->updateFromStarter(v2, seen, installed);
    CHECK(update.buttonsAdded.contains(u"tables#table-key"_s));
    CHECK(update.installed.value(u"tables"_s) == Layout::fingerprint(*v2.page(u"tables"_s)));   // the starter again

    // A newer version still: it comes whole now.
    Layout v3 = v2;
    std::ranges::find(v3.pages, u"tables"_s, &Page::id)->name = u"Tables v3"_s;
    seen << u"tables#table-key"_s;
    update = l->updateFromStarter(v3, seen, update.installed);
    CHECK(update.updated.contains(u"tables"_s));
    l->arrangePages(update.updated);
    CHECK(l->page(u"tables"_s)->name == u"Tables v3"_s);
    CHECK(l->page(u"tables"_s)->zone(u"quick"_s)->rect == QRect(1472, 12, 432, 90));   // and in Modern's places
}

// A food truck's or a shop's own version of a page: shown in its place on
// screens serving that way, the menu pages moved into its frame.
TEST_CASE("Layout: a way of serving's versions stand in for their pages", "[layout][service]")
{
    using namespace vt::layout;
    Layout l;
    Page frame;
    frame.id = u"order-template"_s;
    frame.kind = u"template"_s;
    Zone list;
    list.id = u"order-list"_s;
    list.kind = u"orderList"_s;
    list.rect = QRect(16, 16, 560, 948);
    frame.zones.append(list);
    Page menu;
    menu.id = u"menu-all"_s;
    menu.templateId = frame.id;
    Zone grid;
    grid.id = u"menu"_s;
    grid.kind = u"menuGrid"_s;
    grid.rect = QRect(592, 104, 1312, 860);   // the whole default content area
    menu.zones.append(grid);
    Page truck;
    truck.id = u"order-template-truck"_s;
    truck.kind = u"template"_s;
    truck.variantOf = frame.id;
    truck.service = u"foodTruck"_s;
    truck.contentArea = QRect(16, 200, 1296, 760);
    Zone newOrder;
    newOrder.id = u"flow-new"_s;
    newOrder.kind = u"button"_s;
    newOrder.rect = QRect(756, 976, 300, 88);
    truck.zones.append(newOrder);
    Page login;
    login.id = u"login"_s;
    login.role = u"login"_s;
    l.pages = {frame, menu, truck, login};

    CHECK(l.validate().isEmpty());
    CHECK(l.variantFor(frame.id, {}, u"foodTruck"_s) == l.page(truck.id));
    CHECK_FALSE(l.variantFor(frame.id, {}, u"retail"_s));

    // A restaurant: as they are.
    CHECK(l.forService({}) == l);

    // A truck: the frame is the truck's, under the frame's own id; the menu sits in its content area.
    const Layout t = l.forService(u"foodTruck"_s);
    const Page *shown = t.page(frame.id);
    REQUIRE(shown);
    CHECK(shown->zone(u"flow-new"_s));
    CHECK_FALSE(shown->zone(u"order-list"_s));
    CHECK(shown->variantOf.isEmpty());
    CHECK(shown->kind == u"template"_s);
    CHECK(t.page(u"menu-all"_s)->zone(u"menu"_s)->rect == QRect(16, 200, 1296, 760));
    CHECK(t.page(u"login"_s)->zones.isEmpty());   // no truck version: as it was
    CHECK(t.pageByRole(u"login"_s)->id == u"login"_s);

    // A shop: nothing of its own here.
    CHECK(l.forService(u"retail"_s) == l);

    // Two truck versions of one page: the page check says so.
    Page again = truck;
    again.id = u"order-template-truck-2"_s;
    l.pages.append(again);
    CHECK_FALSE(l.validate().isEmpty());
}
