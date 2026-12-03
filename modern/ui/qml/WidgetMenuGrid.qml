import QtQuick
import QtQuick.Controls.Fusion
import QtQuick.Layouts

// The menu, laid out by itself: a button for every item of a family (or of
// every family, with a chip for each across the top). New items, prices and
// sold-out items show up with no page editing. props.family: one family, or
// empty for all; props.columns; props.photos: show item photos;
// props.search: the items whose name has what's typed (the Find page);
// props.popular: today's best sellers, most sold first (the Popular page).
// The new screens' one-step menu: props.rail (the categories down the left,
// whatever the style), props.find (a Find field over the items: what's typed
// looks through the whole menu) and props.prices (every item's price, even
// in a category that hides them).
Item {
    id: w
    property ZoneItem zone
    readonly property PosService pos: zone ? zone.pos : null
    readonly property string fixedFamily: zone && zone.props && zone.props.family ? zone.props.family : ""
    // Columns: set by the page (0: as many as fit; see MenuButtons).
    readonly property int setColumns: zone && zone.props && zone.props.columns > 0 ? zone.props.columns : 0
    readonly property bool pagePhotos: zone && zone.props && zone.props.photos === true
    readonly property bool findField: zone && zone.props && zone.props.find === true
    readonly property bool alwaysPrices: zone && zone.props && zone.props.prices === true
    // What's typed in the Find field (props.find); emptied once an item is ordered.
    property string query: ""
    readonly property bool finding: findField && query.trim() !== ""
    readonly property bool search: (zone && zone.props && zone.props.search === true) || finding
    readonly property bool popular: zone && zone.props && zone.props.popular === true
    readonly property string typed: !pos ? "" : finding ? query.trim().toLowerCase()
                                  : search ? pos.textEntry.trim().toLowerCase() : ""
    readonly property string face: zone.st.font ?? Ui.font

    readonly property var items: pos ? pos.menuItems.filter(i => !i.modifier) : []
    // The menu's categories with items, in their order (Menu Builder).
    readonly property var categories: pos ? pos.menuCategories.filter(c => c.count > 0) : []
    // The guest's allergies (the check's): items that contain one are marked.
    readonly property var allergies: pos && pos.hasCheck ? (pos.check.allergies ?? []) : []
    // ★ Favorites first: the items marked so, then today's best sellers (12 in all).
    readonly property var favorites: {
        const out = items.filter(i => i.favorite)
        for (const id of (pos ? pos.popularItems : []))
            if (out.length < 12 && !out.some(i => i.id === id)) {
                const i = items.find(x => x.id === id)
                if (i) out.push(i)
            }
        return out.slice(0, Math.max(12, items.filter(i => i.favorite).length))
    }
    // ♥ Mine: what the person logged in orders most (their regulars' usual
    // drinks, the specials they push); once there are a few.
    readonly property var mine: (pos ? pos.myUsuals : []).map(id => items.find(i => i.id === id)).filter(i => i !== undefined)
    readonly property var families: (favorites.length ? ["★"] : []).concat(mine.length >= 4 ? ["♥"] : [])
                                    .concat(categories.map(c => c.id))
    readonly property bool special: family === "★" || family === "♥"
    // The category being shown: the one touched on the menu screen.
    readonly property string chosen: zone && zone.controller ? zone.controller.menuCategory : ""
    readonly property string family: fixedFamily !== "" ? fixedFamily
                                    : families.includes(chosen) ? chosen
                                    : ((categories.find(c => c.now) ?? categories[0] ?? {}).id ?? "")
    function categoryOf(id) { return categories.find(c => c.id === id) ?? ({}) }
    // The category shown: its own button size, photos, prices (Menu Builder).
    readonly property var shownCategory: !search && !popular && !special ? categoryOf(family) : ({})
    // A big family (over 40 items): a row of the letters its items start
    // with; touching one shows only those (again, or All: every one).
    readonly property var inFamily: items.filter(i => i.family === family)
    function initial(i) {
        const m = /[A-Za-z0-9]/.exec(i.name ?? "")
        return m ? m[0].toUpperCase() : "#"
    }
    readonly property var letters: {
        if (search || popular || special || arranging || inFamily.length <= 40)
            return []
        const seen = []
        for (const i of inFamily) {
            const c = initial(i)
            if (!seen.includes(c)) seen.push(c)
        }
        return seen.sort()
    }
    property string letter: ""
    onFamilyChanged: letter = ""
    onLettersChanged: if (letter !== "" && !letters.includes(letter)) letter = ""
    // Searching: every family, best matches first (the name starts with it, then a word does).
    readonly property var shown: {
        if (popular)
            return (pos ? pos.popularItems : []).map(id => items.find(i => i.id === id)).filter(i => i !== undefined)
        if (!search)
            return family === "★" ? favorites : family === "♥" ? mine
                 : letter === "" ? inFamily : inFamily.filter(i => w.initial(i) === letter)
        if (typed === "")
            return []
        const digits = /^[0-9]+$/.test(typed)
        const rank = i => {
            if (digits && i.number && i.number.startsWith(typed))
                return i.number === typed ? 0 : 1            // its number first
            const n = i.name.toLowerCase()
            return n.startsWith(typed) ? 2 : n.split(/[^a-z0-9]+/).some(word => word.startsWith(typed)) ? 3
                 : n.includes(typed) ? 4 : -1
        }
        return items.map(i => ({ item: i, rank: rank(i) })).filter(x => x.rank >= 0)
                    .sort((a, b) => a.rank - b.rank || a.item.name.localeCompare(b.item.name)).map(x => x.item)
    }
    // ★ and ♥ as words (on the chips and the top tabs), or with their icon (the rail).
    function title(f) {
        if (f === "★")
            return rail ? qsTr("Favorites") : qsTr("★ Favorites")
        if (f === "♥")
            return rail ? qsTr("Mine") : qsTr("♥ Mine")
        const name = categoryOf(f).name ?? ""
        return f === "" ? qsTr("Other") : qsTranslate("Page", name !== "" ? name : f.charAt(0).toUpperCase() + f.slice(1))
    }

    readonly property real gap: phone ? 8 : 12
    // A phone: the categories in one row to swipe, and smaller item buttons
    // (more of them on the screen at once).
    readonly property bool phone: zone && zone.controller ? zone.controller.formFactor === "phone" : false
    // Arranging (managers): touch an item, then move it or color it.
    // Kept by the controller: a menu change rebuilds the page.
    property bool arranging: zone && zone.controller ? zone.controller.widgetState(zone.zoneId + ".arranging") === true : false
    property string picked: zone && zone.controller ? (zone.controller.widgetState(zone.zoneId + ".picked") ?? "") : ""
    function setArranging(on) {
        arranging = on
        picked = ""
        zone.controller.setWidgetState(zone.zoneId + ".arranging", on)
        zone.controller.setWidgetState(zone.zoneId + ".picked", "")
    }
    function pick(id) {
        picked = id
        zone.controller.setWidgetState(zone.zoneId + ".picked", id)
    }
    // The style's "menuTabs": "rail" puts the categories in a column down the
    // left (Modern on a register); else in rows across the top.
    readonly property bool rail: !phone && zone && ((zone.props && zone.props.rail === true) || zone.st.menuTabs === "rail")
    // (Finding: the rail stays, so a touch on a category goes back to it.)
    readonly property bool showTabs: (!search || finding) && !popular && fixedFamily === "" && families.length > 1
    readonly property bool mayArrange: pos !== null && pos.loggedIn && pos.can("manager") && !search && !popular

    // Rush Radar: which stations are about to back up, and which aren't
    // (a server can steer a table to what comes out faster).
    RushRadarView {
        id: radar
        visible: false
        active: w.visible && w.pos !== null && w.pos.loggedIn
        pos: w.pos
    }
    readonly property var busy: {
        const out = {}
        for (const s of (radar.radar.stations ?? []))
            if (s.level !== "ok")
                out[s.id] = { wait: s.peakWait, level: s.level, name: s.name }
        return out
    }
    readonly property string busyHint: {
        const all = radar.radar.stations ?? []
        const slow = all.filter(s => s.level !== "ok")
        if (!slow.length)
            return ""
        const quick = all.filter(s => s.level === "ok").map(s => qsTr("%1 %2 min").arg(s.name).arg(s.peakWait))
        return slow.map(s => qsTr("%1 busy: %2 min").arg(s.name).arg(s.peakWait)).join(" · ")
               + (quick.length ? "  ·  " + qsTr("faster: %1").arg(quick.join(", ")) : "")
    }

    ColumnLayout {
        anchors.fill: parent
        spacing: w.gap

        Text {
            textFormat: Text.PlainText
            objectName: "menuBusyHint"
            visible: w.busyHint !== "" && !w.arranging
            Layout.fillWidth: true
            text: "⚠ " + w.busyHint
            color: Ui.warn
            font.family: w.face
            font.bold: true
            font.pixelSize: Math.max(15, w.zone ? w.zone.touch(17) : 20)
            elide: Text.ElideRight
        }

        // Families across the top (only when showing them all). A phone:
        // three to a row; all with one text size, the largest at which each
        // name fits (each shrinking on its own left "Breakfast Plates" tiny
        // beside "Burgers").
        // A phone: one row of chips, each as wide as its name, swiped sideways.
        Flickable {
            id: chips
            objectName: "menuChips"
            visible: w.phone && w.showTabs
            Layout.fillWidth: true
            Layout.preferredHeight: keyH
            readonly property real keyH: w.zone ? w.zone.touch(48) : 56
            readonly property real textPx: w.zone ? w.zone.touch(14) : 20
            contentWidth: chipRow.width
            contentHeight: height
            flickableDirection: Flickable.HorizontalFlick
            boundsBehavior: Flickable.StopAtBounds
            interactive: contentWidth > width + 1
            clip: true
            Row {
                id: chipRow
                spacing: w.gap
                Repeater {
                    model: chips.visible ? w.families : []
                    delegate: WidgetKey {
                        required property string modelData
                        objectName: chips.visible ? "menuFamily-" + modelData : ""
                        width: chipText.advanceWidth(text) * chips.textPx / 100 + chips.keyH * 0.7
                        height: chips.keyH
                        text: w.title(modelData)
                        accent: modelData === w.family
                        pixelSize: chips.textPx
                        onClicked: w.zone.controller.menuCategory = modelData
                    }
                }
                WidgetKey {
                    objectName: chips.visible ? "menuArrange" : ""
                    visible: chips.visible && w.mayArrange && !w.arranging
                    width: chipText.advanceWidth(text) * chips.textPx / 100 + chips.keyH * 0.7
                    height: chips.keyH
                    text: qsTr("Arrange…")
                    pixelSize: chips.textPx
                    onClicked: w.setArranging(true)
                }
            }
            // Measured at a fixed size, then scaled: a measure at textPx went
            // stale when the screen's scale settled (each chip as wide as the row).
            FontMetrics { id: chipText; font.pixelSize: Ui.px(100); font.bold: true; font.family: w.zone ? (w.zone.st.keyFont ?? Ui.font) : Ui.font }
        }

        Flow {
            id: tabs
            Layout.fillWidth: true
            visible: !w.phone && !w.rail && w.showTabs
            spacing: w.gap * 0.6
            // As many as fit at 120 pixels on the screen (a phone: three).
            readonly property real screenWidth: w.width * (w.zone ? w.zone.screenScale : 1)
            readonly property int perRow: Math.max(2, Math.min(6, Math.floor(screenWidth / 120)))
            readonly property real keyW: perRow < 6 ? (w.width - spacing * (perRow - 1)) / perRow
                                                    : Math.max(160, (w.width - spacing * 5) / 6)
            readonly property real keyH: Math.max(56, w.zone ? w.zone.touch(52) : 56)
            FontMetrics { id: tabFont; font.pixelSize: Ui.px(100); font.bold: true; font.family: w.zone ? (w.zone.st.keyFont ?? Ui.font) : Ui.font }
            readonly property real textPx: {
                let px = keyH * 0.38
                for (const f of w.families.map(x => w.title(x)).concat([qsTr("Arrange…")]))
                    px = Math.min(px, (keyW - 16) * 100 / Math.max(1, tabFont.advanceWidth(f)))
                return Math.max(10, px)
            }
            Repeater {
                model: w.families
                delegate: WidgetKey {
                    required property string modelData
                    objectName: tabs.visible ? "menuFamily-" + modelData : ""
                    width: tabs.keyW
                    height: tabs.keyH
                    text: w.title(modelData)
                    accent: modelData === w.family
                    pixelSize: tabs.textPx
                    onClicked: w.zone.controller.menuCategory = modelData
                }
            }
            WidgetKey {
                objectName: tabs.visible ? "menuArrange" : ""
                visible: w.mayArrange && !w.arranging
                width: tabs.keyW
                height: tabs.keyH
                text: qsTr("Arrange…")
                pixelSize: tabs.textPx
                onClicked: w.setArranging(true)
            }
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: w.gap
            // The categories down the left (Modern): each with its color's dot.
            Flickable {
                id: railList
                objectName: "menuRail"
                visible: w.rail && w.showTabs
                Layout.fillHeight: true
                Layout.preferredWidth: Math.min(w.width * 0.25, 340)
                contentHeight: railColumn.height
                clip: true
                boundsBehavior: Flickable.StopAtBounds
                interactive: contentHeight > height + 1
                readonly property real keyH: Math.max(72, w.zone ? w.zone.touch(52) : 72)
                Column {
                    id: railColumn
                    width: railList.width
                    spacing: w.gap * 0.5
                    Repeater {
                        model: railList.visible ? w.families : []
                        delegate: WidgetKey {
                            id: railKey
                            required property string modelData
                            objectName: "menuFamily-" + modelData
                            width: railColumn.width
                            height: railList.keyH
                            text: ""
                            accent: modelData === w.family && !w.finding
                            onClicked: {
                                w.query = ""
                                w.zone.controller.menuCategory = modelData
                            }
                            readonly property string dot: (w.categoryOf(modelData).color ?? "") || (modelData === "★" ? Ui.warn : "")
                            Row {
                                anchors.fill: parent
                                anchors.leftMargin: railList.keyH * 0.3
                                anchors.rightMargin: railList.keyH * 0.2
                                spacing: railList.keyH * 0.22
                                Rectangle {
                                    visible: railKey.dot !== "" && modelData !== "★" && modelData !== "♥"
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: railList.keyH * 0.2; height: width; radius: width / 2
                                    color: railKey.dot || "transparent"
                                }
                                Icon {
                                    objectName: "railIcon-" + (modelData === "★" ? "favorites" : "mine")
                                    visible: modelData === "★" || modelData === "♥"
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: railList.keyH * 0.34; height: width
                                    name: modelData === "★" ? "star" : "heart"
                                    color: railKey.textColor
                                }
                                Text {
                                    textFormat: Text.PlainText
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - railList.keyH * (modelData === "★" || modelData === "♥" ? 0.6 : 0.45)
                                    text: w.title(railKey.modelData)
                                    color: railKey.textColor
                                    font.family: railKey.keySt.keyFont ?? w.face
                                    font.pixelSize: railList.keyH * 0.36
                                    font.bold: true
                                    // "Platos de desayuno" on a small screen: smaller before "…" (one line: the rows stay even)
                                    fontSizeMode: Text.HorizontalFit
                                    minimumPixelSize: Math.round(font.pixelSize * 0.55)
                                    elide: Text.ElideRight
                                }
                            }
                        }
                    }
                    WidgetKey {
                        objectName: railList.visible ? "menuArrange" : ""
                        visible: railList.visible && w.mayArrange && !w.arranging
                        width: railColumn.width
                        height: railList.keyH
                        text: qsTr("Arrange…")
                        fontScale: 0.32
                        onClicked: w.setArranging(true)
                    }
                }
            }
            ColumnLayout {
                Layout.fillWidth: true
                Layout.fillHeight: true
                spacing: w.gap * 0.5
            FindField {
                id: finder
                objectName: "menuFind"
                visible: w.findField && !w.arranging
                Layout.fillWidth: true
                Layout.preferredHeight: Math.max(52, w.zone ? w.zone.touch(48) : 52)
                placeholderText: qsTr("Find an item: name or number")
                font.pixelSize: Math.max(16, w.zone ? w.zone.touch(18) : 20)
                text: w.query
                onEdited: text => w.query = text
            }
            Flickable {
                id: letterStrip
                objectName: "menuLetters"
                visible: w.letters.length > 0
                Layout.fillWidth: true
                Layout.preferredHeight: keyH
                contentWidth: letterRow.width
                clip: true
                flickableDirection: Flickable.HorizontalFlick
                boundsBehavior: Flickable.StopAtBounds
                readonly property real keyH: Math.max(52, w.zone ? w.zone.touch(48) : 52)
                Row {
                    id: letterRow
                    spacing: 4
                    Repeater {
                        model: letterStrip.visible ? [""].concat(w.letters) : []
                        delegate: WidgetKey {
                            required property string modelData
                            objectName: "menuLetter-" + (modelData === "" ? "all" : modelData)
                            width: modelData === "" ? letterStrip.keyH * 1.5 : letterStrip.keyH
                            height: letterStrip.keyH
                            text: modelData === "" ? qsTr("All") : modelData
                            fontScale: 0.36
                            baseColor: w.letter === modelData ? Ui.accent : Ui.key
                            onClicked: w.letter = w.letter === modelData ? "" : modelData
                        }
                    }
                }
            }
            MenuButtons {
                id: grid
                Layout.fillWidth: true
                Layout.fillHeight: true
                items: w.shown
                category: w.shownCategory
                categories: w.categories
                pos: w.pos
                textScale: w.zone ? w.zone.textScale : 1
                busy: w.busy
                setColumns: w.setColumns
                compact: w.phone
                screenScale: w.zone ? w.zone.screenScale : 1
                pagePhotos: w.pagePhotos
                alwaysPrices: w.alwaysPrices
                // Headings and spaces: one category, as arranged in the Menu Builder.
                sectioned: !w.search && !w.popular && !w.special && w.letter === ""
                st: w.zone ? w.zone.st : ({})
                face: w.face
                gap: w.gap
                arranging: w.arranging
                picked: w.picked
                managing: w.mayArrange
                allergies: w.allergies
                onItemTapped: item => {
                    if (w.arranging) w.pick(item.id)
                    else if (item.available) {
                        w.zone.controller.orderItem(item.id, w.search && !w.finding)
                        // Found and ordered: the field empties, ready for the next.
                        if (w.finding) w.query = ""
                    }
                }
                // A manager holds one: changed right here.
                onItemHeld: item => quickCard.edit(item)
            }
            }
        }
        // Arranging: move the picked item, color it, Done.
        RowLayout {
            objectName: "arrangeBar"
            visible: w.arranging
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: w.gap * 0.5
            readonly property real keyH: Math.max(56, w.zone ? w.zone.touch(52) : 56)
            WidgetKey {
                objectName: "arrangeEarlier"
                enabled: w.picked !== ""
                opacity: enabled ? 1 : 0.4
                Layout.preferredWidth: 150; Layout.preferredHeight: parent.keyH
                text: qsTr("◀ Earlier")
                fontScale: 0.34
                onClicked: w.pos.moveMenuItem(w.picked, -1)
            }
            WidgetKey {
                objectName: "arrangeLater"
                enabled: w.picked !== ""
                opacity: enabled ? 1 : 0.4
                Layout.preferredWidth: 150; Layout.preferredHeight: parent.keyH
                text: qsTr("Later ▶")
                fontScale: 0.34
                onClicked: w.pos.moveMenuItem(w.picked, 1)
            }
            // Its color: the store's colors, its own, or one mixed.
            WidgetKey {
                objectName: "arrangeColor"
                enabled: w.picked !== ""
                opacity: enabled ? 1 : 0.4
                Layout.preferredWidth: 170; Layout.preferredHeight: parent.keyH
                readonly property var item: w.pos ? w.pos.menuItems.find(i => i.id === w.picked) : null
                text: "🎨 " + qsTr("Color…")
                baseColor: item && item.buttonColor ? item.buttonColor : Ui.key
                fontScale: 0.32
                onClicked: colorPopup.open()
            }
            WidgetKey {
                objectName: "arrangeEdit"
                enabled: w.picked !== ""
                opacity: enabled ? 1 : 0.4
                Layout.preferredWidth: 140; Layout.preferredHeight: parent.keyH
                text: qsTr("Edit…")
                fontScale: 0.32
                onClicked: {
                    const i = w.items.find(x => x.id === w.picked)
                    if (i) quickCard.edit(i)
                }
            }
            // A new one, in the category shown.
            WidgetKey {
                objectName: "arrangeAdd"
                visible: w.family !== "" && !w.special
                Layout.preferredWidth: 170; Layout.preferredHeight: parent.keyH
                text: qsTr("+ New Item")
                fontScale: 0.32
                onClicked: quickCard.add(w.family)
            }
            Item { Layout.fillWidth: true }
            WidgetKey {
                objectName: "arrangeDone"
                Layout.preferredWidth: 150; Layout.preferredHeight: parent.keyH
                text: qsTr("Done")
                baseColor: Ui.goDark
                fontScale: 0.34
                onClicked: w.setArranging(false)
            }
        }
        Text {
            textFormat: Text.PlainText
            visible: w.shown.length === 0
            Layout.alignment: Qt.AlignHCenter
            text: !w.pos || !w.pos.loggedIn ? ""
                : w.popular ? qsTr("Today's best sellers show up here as orders come in.")
                : w.search ? (w.typed === "" ? qsTr("Type part of a name: \"cob\" finds Cobb.")
                                              : qsTr("Nothing on the menu has \"%1\".").arg(w.typed))
                : qsTr("Nothing on the menu here yet (Manager -> Menu).")
            color: Ui.muted
            font.pixelSize: Ui.px(24)
        }
    }

    Popup {
        id: colorPopup
        objectName: "arrangeColorPopup"
        parent: Overlay.overlay
        anchors.centerIn: parent
        width: Math.min(parent ? parent.width - 32 : 600, 600)
        modal: true
        padding: 16
        contentItem: ColorPicker {
            pos: w.pos
            noneText: qsTr("No color")
            color: {
                const i = w.pos ? w.pos.menuItems.find(x => x.id === w.picked) : null
                return i ? i.buttonColor : ""
            }
            onPicked: c => {
                w.pos.setMenuItemColor(w.picked, c)
                colorPopup.close()
            }
        }
    }

    QuickItemCard {
        id: quickCard
        pos: w.pos
        controller: w.zone ? w.zone.controller : null
    }
}
