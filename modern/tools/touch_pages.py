#!/usr/bin/env python3
"""The new screens' ("touch" style) own pages, written into seed/pages.

  python3 tools/touch_pages.py      write them (run again after changing this)

Each is a version of a starter page (variantOf + inStyle "touch"; a phone's:
the version's own phone version), so a store that switches style gets them in
place of the starter pages it never changed (Layout::forStyle). Kept here,
not by hand, so the phone pages' tab bar is one and the same on each.
"""
import json
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
PAGES = ROOT / "seed/pages"
ACCENT = "#2f6fd6"
DANGER = "#b83232"


def shared(id, x, y, w, h, own=None):
    z = {"id": id, "shared": True, "rect": {"x": x, "y": y, "w": w, "h": h}}
    if own:
        z["own"] = own
    return z


def page(id, name, kind, variant_of, w=1920, h=1080, **extra):
    p = {"schemaVersion": 1, "id": id, "name": name, "kind": kind, "canvas": {"w": w, "h": h}, "grid": 8,
         "variantOf": variant_of}
    p.update(extra)
    return p


def jump(mode, **target):
    return dict({"type": "jump", "mode": mode}, **target)


def command(name):
    return {"type": "command", "name": name}


# What's under More (a phone's tab bar, the register's Tables screen).
MORE = [
    {"id": "takeout", "label": "Takeout", "icon": "shopping-bag", "actions": [command("startTakeout"), jump("index")]},
    {"id": "delivery", "label": "Delivery", "icon": "truck", "actions": [command("startDelivery"), jump("index")]},
    {"id": "tabs", "label": "Bar Tabs", "icon": "beer", "actions": [jump("push", page="tabs")]},
    {"id": "host", "label": "Host Stand", "icon": "users", "actions": [jump("push", page="seating")]},
    {"id": "deliveries", "label": "Deliveries", "icon": "list-checks", "actions": [jump("push", page="deliveries")]},
    {"id": "switch", "label": "Switch User", "icon": "users", "actions": [command("logout")]},
    {"id": "manager", "label": "Manager", "icon": "settings", "manager": True, "actions": [jump("push", role="manager")]},
    {"id": "logout", "label": "Log Out", "icon": "log-out", "actions": [jump("push", role="logout")]},
]

# A phone's way around: Tables, Order, Checks, Pay, More.
TABS = [
    {"id": "tables", "label": "Tables", "icon": "layout-grid", "kinds": ["tables"],
     "actions": [command("releaseCheck"), jump("replace", role="tables")]},
    {"id": "order", "label": "Order", "icon": "utensils", "kinds": ["index", "items", "modifier"],
     "actions": [jump("index")]},
    {"id": "checks", "label": "Checks", "icon": "receipt", "pages": ["check-list"],
     "actions": [jump("push", role="checkList")]},
    {"id": "pay", "label": "Pay", "icon": "credit-card", "kinds": ["settle"], "needsCheck": True,
     "actions": [jump("push", role="settle")]},
    {"id": "more", "label": "More", "icon": "ellipsis", "more": True},
]


def tab_bar(y=2112, h=168):
    return {"id": "tab-bar", "kind": "tabBar", "rect": {"x": 0, "y": y, "w": 1080, "h": h}, "shape": "rect",
            "behavior": "none", "props": {"tabs": TABS, "more": MORE}}


def order_template():
    # The check on the left, the menu (categories, Find and items together)
    # on the right, one row of keys: Tables, Note and More by the check;
    # Void, Pay and Send (the main one, largest) by the menu.
    t = page("order-template-touch", "Order Template (new screens)", "template", "order-template",
             inStyle="touch", contentArea={"x": 592, "y": 8, "w": 1312, "h": 948})
    t["zones"] = [
        shared("order-list", 16, 8, 560, 948, {"props.qualifiers": True}),
        shared("flow-tables", 16, 972, 176, 98, {"props.icon": "layout-grid"}),
        shared("flow-orders", 16, 972, 176, 98, {"props.icon": "list"}),
        shared("flow-logout", 16, 972, 176, 98, {"props.icon": "log-out"}),
        shared("tab-note", 208, 972, 176, 98, {"props.icon": "notebook-pen"}),
        shared("tab-check", 400, 972, 176, 98, {"props.icon": "ellipsis", "label": "More"}),
        shared("flow-void", 592, 972, 200, 98, {"props.icon": "trash-2"}),
        shared("flow-pay", 1336, 972, 260, 98, {"props.icon": "credit-card"}),
        shared("flow-send", 1612, 972, 292, 98, {"props.icon": "send"}),
        shared("flow-manager", 1612, 972, 292, 98, {"props.icon": "settings"}),
    ]
    # A phone: the check on top, the menu under it, Void and Send, the tabs.
    p = page("order-template-touch-phone", "Order Template (new screens, phone)", "template", "order-template-touch",
             1080, 2280, formFactor="phone", contentArea={"x": 16, "y": 660, "w": 1048, "h": 1288},
             hiddenZones=["flow-tables", "flow-orders", "flow-logout", "tab-note", "tab-check", "flow-pay"])
    p["zones"] = [
        shared("order-list", 16, 12, 1048, 636),
        shared("flow-void", 16, 1960, 330, 136),
        shared("flow-send", 362, 1960, 702, 136),
        shared("flow-manager", 362, 1960, 702, 136),
        tab_bar(),
    ]
    return [t, p]


def menus():
    out = []
    for meal, name in [("breakfast", "Breakfast"), ("lunch", "Lunch"), ("dinner", "Dinner")]:
        p = page(f"index-{meal}-touch", f"{name} (new screens)", "index", f"index-{meal}",
                 templateId="order-template", mealPeriod=meal, inStyle="touch")
        p["zones"] = [{"id": "menu", "kind": "menuGrid", "rect": {"x": 592, "y": 8, "w": 1312, "h": 948},
                       "shape": "rect", "behavior": "none", "props": {"rail": True, "find": True, "prices": True}}]
        out.append(p)
    return out


def tables():
    # The room as Modern draws it (its tables and decor, the rooms' buttons
    # over it), and beside it: who's on, New Check (the main key), Open
    # Checks, my checks, and More for the rest.
    # (The tables, decor and room buttons themselves are the store's own, put
    # in by Layout::standIn: here only the key to their colors.)
    base = json.loads((PAGES / "tables.json").read_text())
    modern = base.get("styleRects", {}).get("modern", {})
    r = modern.get("table-key", next(z["rect"] for z in base["zones"] if z["id"] == "table-key"))
    room = [shared("table-key", r["x"], r["y"], r["w"], r["h"])]
    t = page("tables-touch", "Main (new screens)", "tables", "tables", inStyle="touch")
    t["zones"] = room + [
        shared("status", 1472, 12, 432, 140),
        shared("quick", 1472, 168, 432, 150, {"label": "New Check", "props.icon": "plus",
                                              "style.normal.fill": ACCENT}),
        shared("checks", 1472, 334, 432, 110, {"props.icon": "receipt"}),
        shared("my-checks", 1472, 460, 432, 480),
        {"id": "more", "kind": "tabBar", "rect": {"x": 1472, "y": 956, "w": 432, "h": 108}, "shape": "rect",
         "behavior": "none",
         "props": {"tabs": [{"id": "more", "label": "More", "icon": "ellipsis", "more": True}], "more": MORE}},
    ]
    # A phone: the floor plan (its rooms as tabs), its key, New Check, the tabs.
    # (Decor isn't missed on a phone: the floor plan draws the room.)
    shown = {"table-key", "quick"}
    p = page("tables-touch-phone", "Main (new screens, phone)", "tables", "tables-touch", 1080, 2280,
             formFactor="phone", hiddenZones=[z["id"] for z in t["zones"] if z["id"] not in shown])
    p["zones"] = [
        {"id": "floor", "kind": "floorPlan", "rect": {"x": 24, "y": 24, "w": 1032, "h": 1800}, "shape": "rect",
         "behavior": "none", "props": {"tabs": True}},
        shared("table-key", 24, 1836, 1032, 110),
        shared("quick", 24, 1960, 1032, 136),
        tab_bar(),
    ]
    return [t, p]


# The Pay page's keys: their icons (and plainer words).
SETTLE_ICONS = {
    "tender-cash": "banknote", "tender-credit": "credit-card", "tender-gift": "gift", "tender-house": "house",
    "tender-discount": "percent", "tender-comp": "gift", "tender-staff-meal": "utensils", "receipt": "printer",
    "close": "check", "remove-payment": "undo-2", "split": "split", "drawer": "banknote", "ask-tip": "hand-coins",
    "off-amount": "tag", "off-percent": "percent", "coupon": "tag", "done": "chevron-left",
}


def settle():
    # The register: Modern's places, each key with its icon; Close Check the main one.
    base = json.loads((PAGES / "settle.json").read_text())
    modern = base.get("styleRects", {}).get("modern", {})
    t = page("settle-touch", "Pay (new screens)", "settle", "settle", inStyle="touch")
    t["zones"] = []
    for z in base["zones"]:
        r = modern.get(z["id"], z["rect"])
        own = {}
        if z["id"] in SETTLE_ICONS:
            own["props.icon"] = SETTLE_ICONS[z["id"]]
        if z["id"] == "done":
            own["label"] = "Back to Order"
        if z["id"] == "close":
            own["style.normal.fill"] = ACCENT
        t["zones"].append(shared(z["id"], r["x"], r["y"], r["w"], r["h"], own or None))
    # A phone at the table: what's due, Hand to Guest (the main key: the guest
    # tips, pays by card, signs and picks a receipt on this screen), card or
    # cash taken by the server, Close, and the tabs.
    placed = {"payment", "cash-exact", "cash-20", "cash-40", "cash-50", "cash-100", "tender-credit", "tender-cash",
              "close", "receipt", "split", "remove-payment", "tender-gift", "pad"}
    p = page("settle-touch-phone", "Pay (new screens, phone)", "settle", "settle-touch", 1080, 2280,
             formFactor="phone", hiddenZones=[z["id"] for z in t["zones"] if z["id"] not in placed])
    cash = [shared(f"cash-{k}", 16 + i * 212, 636, 200, 100) for i, k in enumerate(["exact", "20", "40", "50", "100"])]
    p["zones"] = [shared("payment", 16, 16, 1048, 608)] + cash + [
        {"id": "hand-guest", "kind": "button", "rect": {"x": 16, "y": 748, "w": 1048, "h": 150}, "shape": "rect",
         "behavior": "blink", "label": "Hand to Guest", "actions": [command("handToGuest")],
         "props": {"icon": "hand-coins"}, "style": {"normal": {"fill": ACCENT}}},
        shared("tender-credit", 16, 910, 520, 116),
        shared("tender-cash", 552, 910, 512, 116),
        shared("close", 16, 1038, 520, 116),
        shared("receipt", 552, 1038, 512, 116),
        shared("split", 16, 1166, 336, 104),
        shared("remove-payment", 368, 1166, 336, 104),
        shared("tender-gift", 720, 1166, 344, 104),
        shared("pad", 16, 1282, 1048, 816),
        tab_bar(),
    ]
    return [t, p]


def main():
    pages = order_template() + menus() + tables() + settle()
    for p in pages:
        (PAGES / f"{p['id']}.json").write_text(json.dumps(p, indent=2, ensure_ascii=False) + "\n")
    print(f"{len(pages)} pages", flush=True)


if __name__ == "__main__":
    main()
