import QtQuick
import QtQuick.Layouts

// A phone's (a handheld's) way around: a row of tabs along the bottom, each
// an icon over a word, lit on its own screens. Set by the page:
//   props.tabs: [{ id, label, icon, actions: [...], kinds: [page kinds it's lit on],
//                  pages: [page ids it's lit on], needsCheck: dimmed with no check open,
//                  more: true (opens the sheet of props.more instead) }]
//   props.more: [{ id, label, icon, actions, manager: only for managers }]
// Their actions run as a button's do (LayoutController::perform).
Item {
    id: w
    property ZoneItem zone
    readonly property PosService pos: zone ? zone.pos : null
    readonly property var controller: zone ? zone.controller : null
    // (Lists from the page come as Qt's lists: told apart by their length, not Array.isArray.)
    function listOf(v) { return v && typeof v === "object" && v.length !== undefined ? Array.from(v) : [] }
    readonly property var tabs: zone && zone.props ? listOf(zone.props.tabs) : []
    readonly property var moreEntries: {
        const all = zone && zone.props ? listOf(zone.props.more) : []
        return all.filter(e => !e.manager || (w.pos && w.pos.can("manager")))
    }
    readonly property bool hasCheck: !!w.pos && w.pos.hasCheck
    readonly property color ink: zone ? (zone.st.textColor ?? Ui.text) : Ui.text
    readonly property string face: zone ? (zone.st.font ?? Ui.font) : Ui.font
    property bool moreOpen: false

    function lit(tab) {
        if (!controller)
            return false
        if (tab.more)
            return moreOpen
        return (tab.pages ?? []).includes(controller.pageId) || (tab.kinds ?? []).includes(controller.pageKind)
    }
    function words(text) { return text ? qsTranslate("Page", text) : "" }

    // The tabs: as wide as each other, the words one size.
    RowLayout {
        anchors.fill: parent
        spacing: 0
        Repeater {
            model: w.tabs
            delegate: Item {
                id: tab
                required property var modelData
                objectName: "tab-" + modelData.id
                readonly property bool on: w.lit(modelData)
                readonly property bool waiting: modelData.needsCheck === true && !w.hasCheck
                Layout.fillWidth: true
                Layout.fillHeight: true
                opacity: waiting ? 0.4 : 1
                // Lit: a bar of the accent over it, its icon and word in the accent.
                Rectangle {
                    visible: tab.on
                    anchors.top: parent.top
                    anchors.horizontalCenter: parent.horizontalCenter
                    width: parent.width * 0.5
                    height: Math.max(3, parent.height * 0.04)
                    radius: height / 2
                    color: Ui.accent
                }
                Column {
                    anchors.centerIn: parent
                    spacing: tab.height * 0.04
                    Icon {
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: tab.height * 0.36
                        height: width
                        name: tab.modelData.icon ?? ""
                        color: tab.on ? Ui.accent : w.ink
                    }
                    Text {
                        textFormat: Text.PlainText
                        anchors.horizontalCenter: parent.horizontalCenter
                        width: tab.width - 4
                        horizontalAlignment: Text.AlignHCenter
                        text: w.words(tab.modelData.label)
                        color: tab.on ? Ui.accent : w.ink
                        font.family: w.face
                        font.pixelSize: tab.height * 0.2
                        font.bold: tab.on
                        fontSizeMode: Text.HorizontalFit
                        minimumPixelSize: Math.round(font.pixelSize * 0.6)
                        elide: Text.ElideRight
                    }
                }
                TapHandler {
                    onTapped: {
                        if (TouchGuard.covered(point.scenePressPosition)) return
                        if (tab.modelData.more) {
                            w.moreOpen = !w.moreOpen
                            return
                        }
                        w.moreOpen = false
                        if (tab.waiting) {
                            w.controller.buzz(true)
                            return
                        }
                        w.controller.perform(tab.modelData.actions ?? [])
                    }
                }
            }
        }
    }

    // More: a sheet over the screen from the tab bar up, one entry a row.
    Item {
        id: sheet
        objectName: "tabMoreSheet"
        visible: w.moreOpen
        parent: w.zone ? w.zone.parent : w
        anchors.fill: parent
        z: 1000
        // Touching outside the list closes it. (A touch on the list reaches
        // this too, the handlers being side by side: that one is the list's.)
        Rectangle {
            anchors.fill: parent
            color: "#99000000"
            TapHandler {
                onTapped: {
                    if (TouchGuard.covered(point.scenePressPosition)) return
                    if (panel.contains(panel.mapFromItem(sheet, point.position))) return
                    w.moreOpen = false
                }
            }
        }
        Rectangle {
            id: panel
            readonly property real rowH: Math.max(w.height * 0.85, w.zone ? w.zone.touch(56) : 56)
            anchors.left: parent.left
            anchors.right: parent.right
            anchors.bottom: parent.bottom
            anchors.bottomMargin: w.zone ? parent.height - w.zone.y : 0
            height: list.height + rowH * 0.4
            color: Ui.panel
            radius: rowH * 0.25
            Column {
                id: list
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.top: parent.top
                anchors.topMargin: panel.rowH * 0.2
                Repeater {
                    model: w.moreOpen ? w.moreEntries : []
                    delegate: Rectangle {
                        id: entry
                        required property var modelData
                        objectName: "tabMore-" + modelData.id
                        width: list.width
                        height: panel.rowH
                        color: press.pressed ? Ui.key : "transparent"
                        Row {
                            anchors.fill: parent
                            anchors.leftMargin: panel.rowH * 0.4
                            spacing: panel.rowH * 0.3
                            Icon {
                                anchors.verticalCenter: parent.verticalCenter
                                width: panel.rowH * 0.42
                                height: width
                                name: entry.modelData.icon ?? ""
                                color: Ui.text
                            }
                            Text {
                                textFormat: Text.PlainText
                                anchors.verticalCenter: parent.verticalCenter
                                text: w.words(entry.modelData.label)
                                color: Ui.text
                                font.family: w.face
                                font.pixelSize: panel.rowH * 0.34
                            }
                        }
                        TapHandler {
                            id: press
                            onTapped: {
                                if (TouchGuard.covered(point.scenePressPosition)) return
                                // (Its actions first: closing the sheet takes this row away.)
                                const actions = entry.modelData.actions ?? []
                                const controller = w.controller
                                w.moreOpen = false
                                controller.perform(actions)
                            }
                        }
                    }
                }
            }
        }
    }
    // A new screen: the sheet closes.
    Connections {
        target: w.controller
        function onPageChanged() { w.moreOpen = false }
    }
}
