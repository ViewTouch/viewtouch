#pragma once

#include "core/rush.hh"
#include "core/check.hh"
#include "core/inventory.hh"
#include "core/tax.hh"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace vt::core {

// A ticket printer. Menu items name the printer their kitchen tickets go to
// ("kitchen", "bar"); receipts go to "receipt".
struct PrinterConfig {
    std::string id;
    std::string name;
    std::string type = "none";   // network | file | cups | none
    std::string host;            // network
    int port = 9100;             // network (raw / JetDirect)
    std::string path;            // file path, or CUPS queue name
    std::string format;          // escpos | text; empty = escpos for network, else text
    int width = 42;              // characters per line
    bool cutter = true;
    bool drawerKick = false;     // cash drawer is wired to this printer
    bool receipts = false;       // offered when a screen asks where a receipt goes
    // ESC/POS letters: empty = PC858 (accents, ñ, £ €; Epson and most), "ascii" = plain letters.
    std::string charset;
    // Network ESC/POS: every screen says when it's out of paper, its cover
    // is open, or it stops answering.
    bool watch = true;
    // It has answered a status question (learned; kept across restarts):
    // when it then goes silent, something's wrong with it. Some printers
    // never answer; they're not warned about.
    bool reportsStatus = false;
    // Label printers (format zpl or tspl): the label's size.
    int labelWidthMm = 51;
    int labelHeightMm = 25;

    std::string effectiveFormat() const { return !format.empty() ? format : type == "network" ? "escpos" : "text"; }
    bool operator==(const PrinterConfig &) const = default;
};

// Per-terminal setup: which printer takes its receipts (and opens its
// drawer). Terminals not listed use the "receipt" printer.
// A place in the kitchen with its own screen: Grill, Fryer, Cold Line.
struct Station {
    std::string id;
    std::string name;

    bool operator==(const Station &) const = default;
};

struct TerminalConfig {
    std::string name;
    std::string receiptPrinter;
    std::string drawer;   // "yes" / "no": has a cash drawer; empty = the store's setting
    // A paired device (tablet, remote terminal): the id it connects as and
    // its secret key (base64). Empty for terminals set up by name only.
    std::string id;
    std::string key;
    std::int64_t pairedAt = 0;
    // Pages to show: "phone" (phone versions), "standard", "selfOrder" (a
    // self-order kiosk for guests), or empty to decide from the screen size.
    std::string screen;
    // Its kitchen screen shows this station (a Station id or a printer id; empty = the page's).
    std::string station;
    bool quiet = false;   // its kitchen screen: no chimes (Sound off)
    // Its own look (a Look id: the bar dark, the patio light); empty = the store's.
    std::string look;
    // The on-screen keyboard for typing: "on", "off", or empty = on (but the
    // phone's or tablet's own keyboard on Android).
    std::string keyboard;
    // Its second screen facing the guests: empty = their order and paying (the
    // customer display); "board" = the Now Serving board, full screen.
    std::string guestScreen;
    // Phone orders need a name before Send here: "yes", "no", or empty = the person's / the store's.
    std::string requireName;
    // Its prep labels print here (a printer id); empty = the store's label printer.
    std::string labelPrinter;
    // Button and check text this much bigger here (percent; 0 = normal). A
    // person's own text size wins while they're logged in.
    int textSize = 0;
    // The text effect here ("none", "embossed", "outline"; empty: the store's).
    std::string textEffect;
    // Status colors (tables, kitchen tickets) that color-blind eyes tell
    // apart, here; a person's own setting adds to it.
    bool colorSafe = false;
    // After a check is paid here: "print" a receipt, "ask" (print, email or
    // none), or nothing (empty). receiptPrinter "ask": choose the printer
    // each time (a handheld).
    std::string afterPaying;
    // Orders opened here start on this menu category (the bar: Drinks); empty: the meal's page.
    std::string startCategory;
    // After a login here, this page (the patio handheld: the Patio floor
    // plan; the takeout tablet: Open Checks); empty = the person's or their job's.
    std::string startPage;
    // Its card reader: "stripe" (a Stripe smart reader this app runs on),
    // "counter:tmr_..." (a Stripe reader beside it, run from the store's
    // computer), "simulated" (approves after a moment: for practice), or none.
    std::string cardReader;
    // How this screen serves: "restaurant", "foodTruck", "retail", or empty =
    // the store's (PosSettings::serviceMode): a restaurant's truck.
    std::string service;

    bool operator==(const TerminalConfig &) const = default;
};

// A part of the day. Index pages whose mealPeriod is this id are the ones the
// "index" jump opens while it lasts. A period runs from its start until the
// next one starts; before the first start of the day the last one continues
// (a dinner that runs past midnight).
struct MealPeriod {
    std::string id;
    std::string name;
    int start = 0;   // minutes after midnight

    bool operator==(const MealPeriod &) const = default;
};

inline std::vector<MealPeriod> defaultMealPeriods()
{
    return {{"breakfast", "Breakfast", 4 * 60}, {"lunch", "Lunch", 11 * 60}, {"dinner", "Dinner", 16 * 60}};
}

// The id of the period running at `minute` (0-1439); empty if there are none.
inline std::string mealPeriodAt(const std::vector<MealPeriod> &periods, int minute)
{
    const MealPeriod *current = nullptr;
    const MealPeriod *latest = nullptr;
    for (const MealPeriod &p : periods) {
        if (!latest || p.start > latest->start)
            latest = &p;
        if (p.start <= minute && (!current || p.start > current->start))
            current = &p;
    }
    return current ? current->id : latest ? latest->id : std::string();
}

// Where cash goes. With a drawer per terminal, cash sales go in the drawer
// of the terminal that closes the check. With server banks, whoever takes
// the cash keeps it in their own bank (no drawer) and turns it in when they
// check out, so any terminal can be used by anyone.
enum class CashMode { TerminalDrawer, ServerBank };

inline std::string toString(CashMode m) { return m == CashMode::ServerBank ? "serverBank" : "drawer"; }
inline CashMode cashModeFromString(const std::string &s)
{
    return s == "serverBank" ? CashMode::ServerBank : CashMode::TerminalDrawer;
}

// Store-wide POS settings, edited on the manager's admin screens.
struct PosSettings {
    std::string storeName = "ViewTouch";
    bool setupDone = false;   // the setup guide was finished (it opens for managers until then)
    // How the store serves (each terminal can say otherwise): "restaurant"
    // (empty: tables, logins), "foodTruck" (no login: straight to ordering
    // and paying; a manager's PIN for the Manager screens) or "retail"
    // (logins, the items first: no tables, no kitchen).
    std::string serviceMode;
    // Food truck: each shift starts with a PIN (their sales and tips, their
    // clock-in) and ends with Log Out; on here, nobody logs in and sales are
    // the Counter's. And whether an order needs a name before Send or Pay
    // (it's called by its number too).
    bool truckNoLogin = false;
    bool truckNeedsName = false;
    // Orders called by number: Send puts the order away (it waits on the
    // Orders page, to open or pay there) and the screen starts the next one.
    bool truckSendNew = true;
    // A restaurant at the counter: quick orders called by their number too
    // (#1, #2... each day), shown on the Now Serving board, the Orders page.
    bool orderNumbers = false;
    std::string currencySymbol = "$";
    // Colors the store mixed itself (custom colors), the newest first.
    std::vector<std::string> customColors;
    // Price changes set for later (Prices… → Later): at `at` (epoch ms) the
    // prices (as Prices… shows them: a JSON list of {id, price, …}) are put
    // on the menu, and the change is gone from here.
    struct PriceChange {
        std::int64_t id = 0;
        std::int64_t at = 0;
        std::string label;     // "Burgers +10%"
        std::string prices;    // JSON
        bool operator==(const PriceChange &) const = default;
    };
    std::vector<PriceChange> priceChanges;
    TaxRates tax;
    // Where the store is, for the rates suggested there (Store Settings ->
    // Taxes; the state is laborState): its ZIP code, which rate in the ZIP
    // applies (the table's words; "" the usual one), and the table's date
    // when its rates were last taken ("" never).
    std::string storeZip;
    std::string taxWhere;
    std::string taxAreaAsOf;
    std::vector<Tender> tenders;
    std::vector<PrinterConfig> printers;
    std::string receiptHeader;   // lines under the store name
    // Choices that cost nothing (No onion, Medium rare) on the guest's
    // receipt; off: only those that change the price (the kitchen gets all).
    bool receiptFreeChoices = false;
    // Items 86'd during service are back on the menu after End of Day.
    bool soldOutBackNextDay = true;
    std::string receiptFooter;
    // Auto-gratuity: added to dine-in checks with at least this many guests.
    std::int64_t gratuityBp = 0;   // 0 = off; 1800 = 18%
    int gratuityMinGuests = 6;
    std::vector<TerminalConfig> terminals;
    // This store's server, as terminals know it (found again after an
    // address change). Made once, on first start.
    std::string serverId;
    std::vector<MealPeriod> mealPeriods = defaultMealPeriods();
    // The menu's categories, in order (an item's family is one's id).
    std::vector<MenuCategory> menuCategories;
    std::vector<ModifierGroup> modifierGroups;

    const ModifierGroup *modifierGroup(const std::string &id) const
    {
        for (const ModifierGroup &g : modifierGroups) {
            if (g.id == id)
                return &g;
        }
        return nullptr;
    }
    CashMode cashMode = CashMode::TerminalDrawer;
    // Whether terminals have a cash drawer, unless set per terminal.
    bool terminalsHaveDrawer = true;
    // Time and overtime: paid breaks count as worked time; overtime after
    // this many hours in a day / in the pay week (0: no such rule); the pay
    // week starts on this weekday (0 Sunday ... 6 Saturday).
    bool paidBreaks = false;
    int overtimeDailyHours = 0;
    // About how many checks a server takes care of in an hour: the forecast's
    // Staff section says how many servers each hour needs.
    int checksPerServerHour = 4;
    int overtimeWeeklyHours = 40;
    // Double time past these hours in a day (California: 12; 0 none), and
    // California's seventh day in a row of the work week.
    int doubleTimeDailyHours = 0;
    bool seventhDayRule = false;
    // The store's state (two letters, "" none chosen): picking one sets its
    // overtime, meal break and gift card rules below (each can be changed).
    std::string laborState;
    // A meal break due by this many hours on the clock (California: 5; 0
    // none): a reminder for the person and Store Check.
    int mealBreakAfterHours = 0;
    // A paid 10-minute rest break every this many hours worked (California
    // and six other states: 4; 0 none): a reminder at login.
    int restBreakEveryHours = 0;
    // Fair workweek (predictive scheduling) laws: NYC, Chicago, Seattle,
    // Philadelphia, San Francisco, Los Angeles, Evanston, Berkeley, Emeryville
    // and Oregon, mostly for chains and large employers. The schedule is
    // posted this many days ahead (14; 0 off): a shift added or taken off
    // inside it is logged (Changes report) and the manager told that
    // predictability pay may be owed. And at least this many hours between
    // one shift's end and the next start (10, NYC 11; 0 off): less is
    // warned about, and marked on the schedule.
    int scheduleNoticeDays = 0;
    int restBetweenShiftsHours = 0;
    // Gift card balances under this are cashed out when asked (California:
    // $10; 0 none).
    std::int64_t giftCardCashBelowCents = 0;
    // IRS Form 8027: tips are allocated when reported tips fall under this
    // share of gross receipts (8%; lower only with the IRS's approval, 2% at least).
    std::int64_t tipAllocationBp = 800;
    int weekStartsOn = 0;
    // Whether people must close (or hand over) their checks before they
    // check out their bank, unless set per employee.
    bool checkoutNeedsClosedChecks = true;
    // Counting a drawer or bank blind: what should be in it stays hidden
    // until it is counted (managers see it, unless set per employee). And
    // the bills and coins it is counted in, in cents, largest first.
    bool blindDrawerCount = false;
    // Voids of sent items and discounts / comps made on a screen ask why,
    // from these lists (unless set per employee); an empty list asks nothing.
    bool askReasons = true;
    // Counting stock: what should be there is shown while counting (else
    // only in the Stock Count report, after: a count not swayed by it).
    bool stockCountShowsExpected = false;
    // Food cost to stay under (percent of the price): a delivery at higher
    // prices says which items went over, and Food Cost suggests a price.
    int targetFoodCostPercent = 30;
    // Store Check: problems up to this id have been seen by a manager.
    std::int64_t problemsSeen = 0;
    // Prep labels print here (a printer id; each screen can say otherwise).
    std::string labelPrinter;
    // Log Waste: why it was thrown away.
    // Stations or printers (name or id) the expediter doesn't see: drinks go
    // out from the bar, not through expo.
    std::vector<std::string> expoSkips{"Bar"};
    std::vector<std::string> wasteReasons{"Dropped or spilled", "Expired or spoiled", "Made wrong",
                                          "Sent back by a guest", "Overcooked or burnt"};
    std::vector<std::string> voidReasons{"Wrong item rung in", "Guest changed their mind", "Took too long",
                                         "Guest didn't like it", "Kitchen mistake"};
    std::vector<std::string> compReasons{"Guest unhappy", "Took too long", "Manager's guest", "Kitchen mistake",
                                         "Regular / VIP"};
    std::vector<std::int64_t> cashDenominations{10000, 5000, 2000, 1000, 500, 100, 25, 10, 5, 1};
    // A second folder every backup is also copied to (a USB drive, a
    // network share), so one dead disk can't take the backups with it.
    std::string backupCopyDir;
    // Encrypted backups: the key made from the backup password, and its salt
    // (base64). Empty: backups are plain copies.
    std::string backupKey;
    std::string backupSalt;
    // Waitlist: quoted minutes for each party ahead, and the text sent when
    // a table is ready ({name}, {store}). textWebhook: where texts are sent
    // (a JSON POST of {to, message}; empty: no texting).
    // Between the store's servers (main and standby): the key the standby
    // replicates with (base64), and how many times a standby took over.
    std::string replicaKey;
    // The store's language: screens without anyone logged in (and people
    // without their own), the customer display, receipts and tickets.
    std::string language = "en";
    // The page each job starts on at login (job -> page id); none: the floor plan.
    std::map<std::string, std::string> startPages;
    // The menu in the store's other languages (language -> English name ->
    // the store's word: "es" -> "Fish Taco" -> "Taco de pescado"): items,
    // categories and choices, on each person's screen in their language.
    std::map<std::string, std::map<std::string, std::string>> menuWords;
    // What "Extra" adds to an item's or a modifier's price: a percent of it
    // and/or an amount (extra cheese: +50%, or +$0.75). 0 and 0: no charge.
    int extraPercent = 0;
    Money extraCharge;
    Money withExtra(Money price) const { return price + price.percent(std::int64_t(extraPercent) * 100) + extraCharge; }
    std::vector<Vendor> vendors;
    // What cash paid out of a drawer is for, for the Expenses report.
    // Franchise fees on net sales (basis points: 500 = 5%), for the Royalty report.
    std::int64_t royaltyBp = 0;
    std::int64_t adFundBp = 0;
    // Chart of accounts for the Accounting report's journal: key -> "4010 Food sales".
    // Keys: sales, sales:<family>, tax, tax:<class>, gratuity, tips, discounts,
    // staffMeals, rounding, giftCardsSold, refunds, paidIn, paidOut,
    // paidout:<expense category>, overShort, tender:<tender id>.
    std::map<std::string, std::string> accounts;
    std::vector<std::string> expenseCategories{"Food & supplies", "Produce", "Ice", "Cleaning", "Repairs", "Other"};
    // Self-order kiosk: send orders to the kitchen as soon as the guest
    // finishes (else when they are paid for at the counter), and how long an
    // untouched order waits before it is cleared.
    bool kioskSendNow = false;
    int kioskIdleSeconds = 90;
    // A slip from the kiosk's receipt printer when the guest places the
    // order: the number to show at the counter, and what they ordered.
    bool kioskSlip = true;
    // How the self-order kiosk looks and what it asks (its accent color,
    // logo and pictures are the customer display's). Colors "#rrggbb";
    // empty = the usual.
    struct KioskLook {
        std::string background, card, go, text, font, welcome;
        int sizePercent = 100;
        bool askWhere = true;    // For Here / To Go
        bool askName = true;     // the name for calling the order
        bool easyReach = true;   // the Easy Reach button
        bool operator==(const KioskLook &) const = default;
    } kioskLook;
    int serverTerm = 0;
    // The builds this store has run, oldest first (the last 50): each when it
    // first started here. Store Settings -> About lists them.
    struct BuildRun {
        std::string version;   // 0.9.1283
        int number = 0;
        std::string commit;
        std::int64_t at = 0;
        bool operator==(const BuildRun &) const = default;
    };
    std::vector<BuildRun> builds;
    // Log a screen out after this many idle minutes (0: never).
    int autoLogoutMinutes = 0;
    // A phone (handheld) whose screen was off this long asks for a PIN again
    // (its check comes back when they log in). -1: never.
    int phoneLockSeconds = 30;
    // How every screen looks: "classic" (raised buttons, textures),
    // "modern" (flat, bordered, the Inter font) or "touch" (New Screens:
    // Modern's look, its own pages for the menu, the check and the
    // handhelds). See Layout::useStyle.
    std::string style = "classic";
    std::string styleBefore;   // the style before Try the New Screens (Leave goes back to it)
    // Keys' and labels' text: plain ("none" or empty), raised ("embossed")
    // or with an edge ("outline"). A screen's or a person's own wins.
    std::string textEffect;
    // Phones and tablets get the store's newer app by themselves while
    // nobody is logged in on them (Android still asks before installing).
    bool screensUpdate = true;
    // Dim a screen nobody has touched for this long (0: never). Kitchen,
    // bar and expo screens and the self-order kiosk stay on.
    int screenSaverMinutes = 10;
    // A table seated longer than this is marked on the floor plan.
    int tableLongMinutes = 90;
    // A prep count this low shows how many are left on its button.
    int prepLowAt = 10;
    // During a rush, no receipt is printed unless asked for.
    bool rushNoReceipt = true;
    // The menu board shows the orders that are ready beside the menu.
    bool menuBoardOrders = false;
    // The store's secret for receipts' return codes (receiptCode); made once.
    std::string receiptKey;
    // A retail receipt ends with a barcode of its sale, scanned for a return.
    bool receiptBarcode = true;
    // Items come back within this many days of the sale (0: any time).
    int returnDays = 30;
    // Cashiers take returns with a receipt; without one it's a manager's.
    bool cashierReturns = false;
    // A table seated this long with nothing ordered: its server is reminded.
    int orderWaitMinutes = 8;
    // This long since the server last sent, took a payment or checked on the table: reminded.
    int checkBackMinutes = 20;
    // Expo (or the last station) bumps an order: its server is told.
    bool foodReadyNotice = true;
    // Cash Exact and $20 beside Pay on bar tabs, to-go and quick sales.
    bool fastCash = true;
    // Alcohol asks the server to check the guest's ID, once a check.
    bool idCheck = true;
    // How old a guest must be to drink.
    int idAge = 21;
    // Kitchen and bar screens chime for new and late orders.
    bool kitchenSounds = true;
    // A table waiting this long to be cleaned is marked.
    int busMinutes = 5;
    // Clock in only near a scheduled shift (managers excepted), from this
    // many minutes before it starts until it ends.
    bool scheduleRequired = false;
    int clockInEarlyMinutes = 15;
    // Tip-outs: a share of each person's tips ("tips") or sales ("sales")
    // goes to everyone of `role` who worked today, split by hours.
    struct TipOut {
        std::string role;
        std::int64_t percentBp = 0;
        std::string basis = "tips";
        bool operator==(const TipOut &) const = default;
    };
    std::vector<TipOut> tipOuts;
    // The tip pool: each job's share for an hour worked (100: a full share;
    // none: not in the pool). Everyone in it puts in their tips (after
    // tip-outs) and takes out by hours times share.
    std::map<std::string, int> tipPool;
    // Ask at clock out for the cash tips kept (they count toward tips, and
    // the pool).
    bool declareCashTips = false;
    // Loyalty: points per dollar spent (after discounts), and what they buy.
    struct Reward {
        int points = 0;
        Money value;
        bool operator==(const Reward &) const = default;
    };
    // The customer display: a logo (an image file), an accent color, and
    // what it shows between guests (one message per slide; "image:<file>"
    // for a picture).
    std::string displayLogo;     // the store's logo: a picture ref ("store:logo.png") or path
    bool receiptLogo = false;    // printed at the top of receipts (ESC/POS printers)
    std::string displayAccent = "#2f6fd6";
    std::vector<std::string> displaySlides;
    bool loyaltyEnabled = false;
    int pointsPerDollar = 1;
    std::vector<Reward> rewards;
    // Promotions, applied by themselves while they run: percent off the
    // matching items, or (buy > 0) "buy `buy`, get `get` at percent off".
    // No categories or items: the whole order. A coupon (a code) applies
    // only to checks it was typed or scanned on.
    struct Promotion {
        std::string id;
        std::string name;
        bool active = true;
        std::vector<std::string> families;   // menu families it covers
        std::vector<std::string> items;      // and/or menu item ids
        std::int64_t percentBp = 0;          // 5000 = half off, 10000 = free
        int buy = 0;
        int get = 0;
        int startMinute = 0;                 // start == end: all day
        int endMinute = 0;
        int days = 0x7F;                     // bit 0 Sunday ... bit 6 Saturday
        std::string code;                    // a coupon's code ("SAVE5"; any case); empty: by itself
        Money amount;                        // a fixed amount off instead of a percent
        Money minimum;                       // only on orders of at least this (items)
        std::string fromDay;                 // "2026-11-01": its first day (empty: now)
        std::string untilDay;                // ...and its last (empty: no end)
        int maxUses = 0;                     // checks it may be used on (0: any number)
        int uses = 0;                        // closed checks it was used on
        bool operator==(const Promotion &) const = default;
    };
    std::vector<Promotion> promotions;
    int waitMinutesPerParty = 10;
    // Hosts take payments (and open the servers' checks to): Pay This Table on
    // the host stand, when a server is busy. A person's own permissions still win.
    bool hostsTakePayments = false;
    // Kitchen display: a ticket turns yellow after warn minutes, red after late.
    // What each item usually takes, sent to made (seconds, item id -> a
    // running average): kitchen tickets are late past their slowest item's.
    std::map<std::string, int> prepSeconds;
    // Each station's pace (ticket time against the line ahead), learned as
    // tickets are bumped: Rush Radar's half hour ahead.
    std::map<std::string, StationPace> stationPace;
    // The maintainer's code (hashed, as staff PINs): set on the store's
    // computer (vtmodern --maintainer-pin), never on a screen. Empty: none.
    std::string maintainerPinSalt;
    std::string maintainerPinHash;
    int kitchenWarnMinutes = 8;
    int kitchenLateMinutes = 15;
    // Orders for later go to the kitchen this long before they're due.
    int laterLeadMinutes = 20;
    // After Send on a table's check: back to the floor plan (the next table).
    // On to start (saved as "afterSendTables"; the old "sendToTables" was
    // only ever its default, so it's read as on).
    bool sendToTables = true;
    // Cash that covers a quick or takeout order closes it (the change still
    // shows): one touch less at the counter. Tables, tabs and cards stay
    // open until closed (a tip may still come).
    bool closeWhenPaid = false;
    // Loss alerts (Dashboard): a void of an item already sent of at least
    // watchVoid, a discount or comp of at least watchComp (or half its check),
    // a payment taken back after the check printed, a cash check reopened, a
    // refund, a third no-sale in an hour by one person. Off: none.
    bool watch = true;
    Money watchVoid = Money::fromCents(2000);
    Money watchComp = Money::fromCents(2500);
    std::int64_t alertsSeenAt = 0;   // the managers have seen the alerts up to then
    // Profit coach tips put off (Not Now): tip id -> until (epoch ms).
    std::map<std::string, std::int64_t> coachDismissed;
    // Phone orders: a name before Send (and an address for deliveries);
    // employees and terminals can say otherwise.
    bool requireOrderName = false;
    // The ready time quoted on takeouts and deliveries: the usual minutes, plus
    // this much for each order the kitchen is still working on.
    int takeoutMinutes = 15;
    int deliveryMinutes = 35;
    int minutesPerOrderWaiting = 2;
    Money deliveryFee;   // added to deliveries when sent (0: none)
    // Whether the delivery fee goes to the driver: receipts say so either
    // way (California and others: a fee may not look like the driver's tip).
    bool deliveryFeeToDriver = false;
    // Card readers: the store's Stripe secret key (stays on the store's
    // computer: it gets the readers' connection tokens and makes refunds),
    // and the currency cards are charged in.
    std::string stripeSecretKey;
    // Cards taken while the internet is down (Stripe readers running
    // ViewTouch): the bank only sees them later, so the store takes the risk
    // of a decline. Off unless turned on; then up to so much each, and so
    // much waiting in all (cents).
    bool offlineCards = false;
    std::int64_t offlineCardMax = 10000;
    std::int64_t offlineCardTotal = 100000;
    std::string cardCurrency = "usd";
    // A credit card surcharge (basis points: 300 = 3%; 0 = none): added to
    // what a credit card pays, on a reader that says it's credit (never a
    // debit or prepaid card). Capped by the store's state (surchargeCapBp).
    std::int64_t surchargeBp = 0;
    // Cash discount (dual pricing): the menu's prices are the card prices,
    // and a check paid all in cash takes this much off (basis points).
    std::int64_t cashDiscountBp = 0;
    // Holding a bar tab's card: how much the bank sets aside (0: tabs don't hold cards).
    std::int64_t tabHold = 5000;
    // Stripe countertop readers paired with the store (Manager -> Card
    // Readers), the Stripe location they belong to, and where card tips are
    // asked: "" the customer display, "reader" on the reader's screen.
    struct StripeReader {
        std::string id;           // tmr_...
        std::string label;
        std::string deviceType;   // stripe_s700, bbpos_wisepos_e, simulated_wisepos_e...
        bool operator==(const StripeReader &) const = default;
    };
    std::vector<StripeReader> stripeReaders;
    std::string stripeLocation;
    std::string cardTipOn;
    // The guest signs on the screen for a card payment: "never" (the
    // usual), "over" (at signatureOver or more, the tip in) or "always".
    // Kept on the payment, printed on the merchant's copy.
    std::string signature = "never";
    std::int64_t signatureOver = 2500;   // cents
    // Messages posted until a time (the original's Expire Messages): every
    // screen shows them, to each person, until then.
    struct Notice {
        std::int64_t id = 0;
        std::int64_t at = 0;
        std::int64_t until = 0;
        std::string from, to, text;
        bool operator==(const Notice &) const = default;
    };
    std::vector<Notice> notices;
    // Notes from one shift's manager to the next ("walk-in door sticks"): each
    // manager sees them when they log in, until they've read them (a week at most).
    struct HandoffNote {
        std::int64_t id = 0;
        std::int64_t at = 0;
        std::string from, text;
        std::vector<std::string> readBy;   // employee ids
        bool operator==(const HandoffNote &) const = default;
    };
    std::vector<HandoffNote> handoffNotes;
    // Changes managers made to time punches, with why (the last 500): the
    // Labor report lists them.
    struct PunchChange {
        std::int64_t at = 0;
        std::int64_t punchId = 0;
        std::string by, employee, what, why;
        bool operator==(const PunchChange &) const = default;
    };
    std::vector<PunchChange> punchChanges;
    // Asked for on the Time Clock, decided by a manager (Schedule -> Requests):
    // a day off, or giving a shift away (someone takes it, then it's approved).
    struct StaffRequest {
        std::int64_t id = 0;
        std::string kind;          // "timeOff" | "swap"
        std::string employeeId;
        std::int64_t at = 0;       // when asked
        std::int64_t day = 0;      // time off: that day's midnight
        std::int64_t shiftId = 0;  // swap: the shift given away
        std::string takerId;       // swap: who takes it (empty: up for grabs)
        std::string note;          // the reason
        std::string status = "pending";   // pending | approved | denied | cancelled
        std::string decidedBy;
        std::int64_t decidedAt = 0;
        bool operator==(const StaffRequest &) const = default;
    };
    std::vector<StaffRequest> staffRequests;
    // Opening and closing checklists (Store settings), and what's been done
    // on them this business day (checklistDayId): who ticked what, when.
    std::vector<std::string> openingChecklist;
    std::vector<std::string> closingChecklist;
    struct ChecklistTick {
        std::string list, task, by;
        std::int64_t at = 0;
        bool operator==(const ChecklistTick &) const = default;
    };
    std::int64_t checklistDayId = 0;
    // Tables the host stand marked: "dirty" (until bussed), "reserved" for a
    // party, or "joined" to another table for a big party (`with`).
    struct TableState {
        std::string table, state, with, by;
        std::int64_t partyId = 0;
        std::int64_t since = 0;
        bool operator==(const TableState &) const = default;
    };
    std::vector<TableState> tableStates;
    // Server sections: tables in each, and who works it (kept from day to day).
    struct Section {
        std::string name, color;
        std::vector<std::string> tables;
        std::string serverId;
        bool operator==(const Section &) const = default;
    };
    std::vector<Section> sections;
    // Today's prep counts on a truck: how many were made of an item, and how
    // many have been sent since (Prep). At none left it is sold out until more
    // are made; End of Day clears them.
    struct PrepCount {
        std::string itemId;
        int made = 0;
        int sold = 0;
        bool operator==(const PrepCount &) const = default;
    };
    std::vector<PrepCount> prepCounts;
    // Rush: every screen skips the tip question and the receipt, Pay sends
    // first, and the menu keys get bigger. Until turned off, or End of Day.
    bool rush = false;
    std::vector<ChecklistTick> checklistTicks;
    // Kitchen stations, each with its own screen (Manager -> Menu: where an item is made).
    std::vector<Station> stations;
    // Tip choices offered to the guest (percent of the check before gratuity).
    std::vector<int> tipPercents{15, 18, 20, 25};
    std::string tableReadyText = "Hi {name}, your table at {store} is ready! Please come to the host stand.";
    // Texted when an order called by number is ready (its guest's phone on
    // the check); empty: no text. {name}, {number}, {store}.
    std::string orderReadyText;
    std::string textWebhook;

    bool hasDrawer(const std::string &terminal) const
    {
        for (const TerminalConfig &t : terminals) {
            if (t.name == terminal && !t.drawer.empty())
                return t.drawer == "yes";
        }
        return terminalsHaveDrawer;
    }

    std::string receiptPrinterFor(const std::string &terminal) const
    {
        for (const TerminalConfig &t : terminals) {
            if (t.name == terminal && !t.receiptPrinter.empty() && t.receiptPrinter != "ask")
                return t.receiptPrinter;
        }
        return "receipt";
    }

    const TerminalConfig *pairedTerminal(const std::string &id) const
    {
        for (const TerminalConfig &t : terminals) {
            if (!id.empty() && t.id == id && !t.key.empty())
                return &t;
        }
        return nullptr;
    }

    const PrinterConfig *printer(const std::string &id) const
    {
        for (const PrinterConfig &p : printers) {
            if (p.id == id)
                return &p;
        }
        return nullptr;
    }

    const Tender *tender(const std::string &id) const
    {
        for (const Tender &t : tenders) {
            if (t.id == id)
                return &t;
        }
        return nullptr;
    }

    bool operator==(const PosSettings &) const = default;
};

// What each US state's law adds to the federal rules (overtime past 40 hours
// a week everywhere): daily overtime and double time, the seventh-day rule,
// when a meal break is due, and gift card balances it must cash out.
// The usual rule for restaurant staff; exemptions and special cases are
// for the store's accountant.
struct StateRules {
    const char *code;
    const char *name;
    int dailyOvertime = 0;
    int dailyDouble = 0;
    bool seventhDay = false;
    int mealBreakAfter = 0;
    std::int64_t giftCardCashBelowCents = 0;
    int restBreakEvery = 0;   // a paid 10-minute rest break every this many hours worked
};
const std::vector<StateRules> &stateRules();
// The most a credit card surcharge may be in a state (basis points): 0 where
// they're not allowed (Connecticut, Massachusetts, Maine), 200 in Colorado,
// else 300 (the card networks' cap). Not legal advice: rules change.
std::int64_t surchargeCapBp(const std::string &state);
const StateRules *stateRulesFor(const std::string &code);
// The store's state chosen: its rules into the settings.
void applyStateRules(PosSettings &s, const std::string &code);

// Each state's minimum wage, and the least cash wage for tipped employees
// (the same where no tip credit is allowed), from the US Department of
// Labor's tables (July 1, 2026; Florida's September 30, 2026). Where a state
// has several (New York, Oregon by region; Connecticut by job) the lowest, so
// a warning is never wrong; cities may have higher ones of their own.
struct MinimumWage {
    const char *code;
    std::int64_t cents = 0;
    std::int64_t tippedCents = 0;
};
inline constexpr const char *kMinimumWagesAsOf = "2026-09-30";
const MinimumWage &minimumWageFor(const std::string &state);   // federal ($7.25, $2.13) when not chosen

} // namespace vt::core
