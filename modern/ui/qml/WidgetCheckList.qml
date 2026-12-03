import QtQuick
import QtQuick.Controls.Fusion

// Every open check as a card; touch one to work on it. props.mode:
//   (none)  open it
//   merge   merge it into the check you are on, then go back
//   closed  checks closed today (managers): reopen one and go to Settle
//   tabs    the bar's open tabs: open one
//   mine    the logged-in person's own, with no My / All switch (a short list beside the tables)
Item {
    id: w
    property ZoneItem zone
    // Page pixels, bigger on a phone (ZoneItem.phoneText).
    function px(n) { return Ui.px(n) * (zone ? zone.phoneText : 1) }
    readonly property PosService pos: zone ? zone.pos : null
    readonly property string face: zone.st.font ?? Ui.font
    function lastRoundText(m) { return m < 1 ? qsTr("last round just now") : qsTr("last round %1 ago").arg(minutesText(m)) }
    function minutesText(m) { return m < 60 ? qsTr("%1m").arg(m) : qsTr("%1h %2m").arg(Math.floor(m / 60)).arg(m % 60) }
    readonly property string mode: zone && zone.props && zone.props.mode ? zone.props.mode : ""
    readonly property var checks: {
        if (!pos) return []
        if (mode === "closed") return pos.closedChecks
        if (mode === "merge") return pos.openChecks.filter(c => !c.current)
        if (mode === "tabs") return pos.openChecks.filter(c => c.type === "tab")
        if (mode === "mine") return pos.openChecks.filter(c => c.forMe)
        if (filter !== "") return pos.openChecks.filter(c => c.label === filter)   // a table's: all of them
        return showAll ? pos.openChecks : pos.openChecks.filter(c => c.forMe)
    }
    // The closed checks come to a handheld only while a list shows them.
    readonly property bool wantsClosed: pos !== null && mode === "closed"
    property bool asked: false
    function ask(on) {
        if (on === asked || !pos) return
        asked = on
        pos.want("closedChecks", on)
    }
    onWantsClosedChanged: ask(wantsClosed)
    Component.onCompleted: ask(wantsClosed)
    Component.onDestruction: ask(false)

    // Open checks: yours (and the counter's kiosk orders), or everyone's to see.
    property bool showAll: false
    readonly property bool choosesWhose: mode === "" && filter === ""
    // A table with several checks (after a split) shows only its checks.
    readonly property string filter: pos ? pos.checkFilter : ""

    // My Checks | All Checks
    Row {
        id: whose
        visible: w.choosesWhose
        anchors { left: parent.left; top: parent.top; margins: 16 }
        height: visible ? Math.max(112, w.zone ? w.zone.touch(48) : 0) : 0   // a finger, any screen
        spacing: 10
        Repeater {
            model: [{ all: false, text: qsTr("My Checks") }, { all: true, text: qsTr("All Checks") }]
            delegate: WidgetKey {
                required property var modelData
                objectName: modelData.all ? "allChecks" : "myChecks"
                width: 280
                height: whose.height
                fontScale: 0.36
                text: modelData.text
                accent: w.showAll === modelData.all
                onClicked: w.showAll = modelData.all
            }
        }
    }

    Rectangle {
        id: banner
        visible: w.filter !== ""
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.top: parent.top
        anchors.margins: 16
        height: visible ? 64 : 0
        radius: 10
        color: "#2b62b0"
        Text {
            textFormat: Text.PlainText
            anchors.verticalCenter: parent.verticalCenter
            anchors.left: parent.left
            anchors.leftMargin: 20
            text: qsTr("Checks at %1 — touch here to show all").arg(w.filter)
            color: "white"
            font.family: w.face
            font.pixelSize: w.px(26)
        }
        TapHandler { onTapped: { if (TouchGuard.covered(point.scenePressPosition)) return; w.pos.checkFilter = "" } }
    }

    GridView {
        id: grid
        ScrollBar.vertical: TouchScrollBar { id: gridBar; needed: Math.ceil(grid.count / grid.columns) * w.px(170) > grid.height }
        anchors.fill: parent
        anchors.margins: 16
        anchors.topMargin: whose.visible ? 144 : banner.visible ? 96 : 16
        clip: true
        readonly property int columns: Math.max(1, Math.floor((width - gridBar.width - 4) / w.px(320)))
        cellWidth: Math.max(w.px(280), (width - gridBar.room) / columns)
        cellHeight: w.px(170)
        // Only the checks that changed drawn again (any screen's change reaches every list).
        model: LiveList { rows: w.checks }

        delegate: Item {
            id: card
            required property var modelData
            width: grid.cellWidth
            height: grid.cellHeight

            ZoneShape {
                anchors.fill: parent
                anchors.margins: 8
                st: ({ fill: tap.pressed ? "#3b4556" : (card.modelData.mine ? "#1f5f3a" : Ui.button),
                       frame: "raised", frameWidth: 3, radius: 14, shadow: 4 })
                // Someone else's you may not open (a manager's PIN can).
                opacity: card.locked ? 0.55 : 1
            }
            readonly property bool locked: w.mode === "" && card.modelData.mayOpen === false
            Icon {
                objectName: "lockedIcon"
                visible: card.locked
                anchors { right: parent.right; top: parent.top; margins: 22 }
                width: w.px(24)
                height: w.px(24)
                name: "lock"
                color: "white"
            }
            Column {
                anchors.fill: parent
                anchors.margins: 24
                spacing: 4
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    text: card.modelData.label
                    color: "white"
                    font.family: w.face
                    font.pixelSize: w.px(30)
                    font.bold: true
                    elide: Text.ElideRight
                }
                Text {
                    textFormat: Text.PlainText
                    text: card.modelData.total
                    // A tab near its card's hold: orange (time for a bigger hold, or to close).
                    color: w.mode === "tabs" && card.modelData.nearHold ? "#ffb347" : "white"
                    font.family: w.face
                    font.pixelSize: w.px(26)
                }
                Text {
                    textFormat: Text.PlainText
                    width: parent.width
                    text: (card.modelData.customer && card.modelData.customer !== card.modelData.label
                           ? card.modelData.customer + " · " : "")
                          + (w.mode === "tabs"
                             // Open 1h 20m · last round 12m ago
                             ? qsTr("open %1").arg(w.minutesText(card.modelData.minutes))
                               + (card.modelData.lastSentAt > 0 ? " · " + w.lastRoundText(Math.max(0, Math.floor((Date.now() - card.modelData.lastSentAt) / 60000))) : "")
                             : w.mode === "closed"
                             ? qsTr("%1 · closed %2 · #%3").arg(card.modelData.server).arg(card.modelData.closed).arg(card.modelData.id)
                             : card.modelData.due ? qsTr("%1 · ready %2").arg(card.modelData.server).arg(card.modelData.due)
                             : qsTr("%1 · %2 min").arg(card.modelData.server).arg(card.modelData.minutes))
                          + (card.modelData.busyOn ? " · " + qsTr("on %1").arg(card.modelData.busyOn) : "")
                    color: Ui.textSoft
                    font.family: w.face
                    font.pixelSize: w.px(20)
                    elide: Text.ElideRight
                }
                // The card held for the tab.
                Text {
                    objectName: "tabHold"
                    textFormat: Text.PlainText
                    visible: w.mode === "tabs" && !!card.modelData.hold
                    width: parent.width
                    text: "💳 " + (card.modelData.hold ?? "")
                    color: card.modelData.nearHold ? "#ffb347" : Ui.textSoft
                    font.family: w.face
                    font.pixelSize: w.px(20)
                    elide: Text.ElideRight
                }
            }
            TapHandler {
                id: tap
                onTapped: {
                    if (TouchGuard.covered(point.scenePressPosition)) return   // the keyboard's touch
                    if (w.mode === "merge") {
                        w.pos.mergeCheck(card.modelData.id)
                        w.zone.controller.goBack()
                    } else if (w.mode === "closed") {
                        w.pos.reopenCheck(card.modelData.id)
                        w.zone.controller.jumpTo("settle")
                    } else {
                        w.zone.controller.openCheck(card.modelData.id)
                    }
                }
            }
        }

        Text {
            textFormat: Text.PlainText
            anchors.centerIn: parent
            visible: grid.count === 0
            text: (w.choosesWhose && !w.showAll) || w.mode === "mine" ? qsTr("You have no open checks")
                 : w.mode === "closed" ? qsTr("No checks closed today")
                 : w.mode === "tabs" ? qsTr("No tabs open. Touch New Tab… to start one.")
                 : w.mode === "merge" ? qsTr("No other open checks") : qsTr("No open checks")
            color: Ui.muted
            font.family: w.face
            font.pixelSize: w.px(32)
        }
    }
}
