import QtQuick
import QtQuick.Layouts

// A handheld handed to the guest at the table (Hand to Guest): the whole
// screen is theirs: what they had, a tip, Pay by card, a signature when the
// store asks, a receipt. Nothing of the server's is reachable; Staff, and the
// server's PIN (or a manager's), gives it back.
Item {
    id: g
    objectName: "guestHandoff"
    property PosService pos
    property var controller   // a card goes to the reader through it, as any card key's does
    readonly property var prompt: pos ? pos.customerPrompt : ({})
    readonly property bool held: prompt.handedToGuest ?? false
    // Their turn to pay: the tip chosen (or not asked), nothing to sign, something due.
    readonly property bool canPay: held && !!pos && pos.hasCheck && !(prompt.askingTip ?? false)
                                   && !(prompt.askingSignature ?? false) && (prompt.due ?? "") !== ""
    readonly property real unit: Math.max(14, Math.min(width, height) / 24)
    visible: held
    onHeldChanged: { pin = ""; asking = false }
    property bool asking: false   // the staff PIN pad is up
    property string pin: ""

    // Touches stop here: nothing behind is the guest's.
    MouseArea { anchors.fill: parent; hoverEnabled: true }

    // Made only while the guest has the screen (not a second customer display
    // on every screen, hidden).
    Loader {
        anchors.fill: parent
        anchors.bottomMargin: payKey.visible ? payKey.height + g.unit : 0
        active: g.held
        sourceComponent: CustomerDisplay { pos: g.pos }
    }

    // Pay by card: the main thing to do, at the bottom where a thumb is.
    Rectangle {
        id: payKey
        objectName: "guestPay"
        visible: g.canPay && !g.asking
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: g.unit * 0.6
        height: g.unit * 3.2
        radius: height * 0.2
        color: payTap.pressed ? Qt.lighter(Ui.accent, 1.3) : Ui.accent
        Row {
            anchors.centerIn: parent
            spacing: g.unit * 0.5
            Icon {
                anchors.verticalCenter: parent.verticalCenter
                width: g.unit * 1.4
                height: width
                name: "credit-card"
                color: "white"
            }
            Text {
                textFormat: Text.PlainText
                anchors.verticalCenter: parent.verticalCenter
                text: qsTr("Pay %1 by card").arg(g.prompt.due ?? "")
                color: "white"
                font.pixelSize: g.unit * 1.2
                font.bold: true
            }
        }
        TapHandler { id: payTap; onTapped: g.controller.perform([{ type: "tender", tender: "credit" }]) }
    }

    // Staff: back to the server, by a PIN.
    Rectangle {
        objectName: "guestStaff"
        visible: !g.asking
        anchors.top: parent.top
        anchors.right: parent.right
        anchors.margins: g.unit * 0.4
        width: staffWord.implicitWidth + g.unit * 1.2
        height: g.unit * 1.8
        radius: height / 2
        color: "#2a313d"
        opacity: 0.85
        Text {
            id: staffWord
            textFormat: Text.PlainText
            anchors.centerIn: parent
            text: qsTr("Staff")
            color: "#c8d0dc"
            font.pixelSize: g.unit * 0.8
        }
        TapHandler { onTapped: { g.pin = ""; g.asking = true } }
    }

    Rectangle {
        objectName: "guestStaffPad"
        anchors.fill: parent
        visible: g.asking
        color: "#f00f1318"
        ColumnLayout {
            anchors.centerIn: parent
            width: Math.min(parent.width * 0.86, g.unit * 18)
            spacing: g.unit * 0.5
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.WordWrap
                text: qsTr("Your PIN to take the screen back")
                color: "white"
                font.pixelSize: g.unit
                font.bold: true
            }
            Text {
                textFormat: Text.PlainText
                Layout.alignment: Qt.AlignHCenter
                text: "•".repeat(g.pin.length) || " "
                color: "white"
                font.pixelSize: g.unit * 1.6
            }
            GridLayout {
                Layout.fillWidth: true
                columns: 3
                rowSpacing: g.unit * 0.4
                columnSpacing: g.unit * 0.4
                Repeater {
                    model: ["1", "2", "3", "4", "5", "6", "7", "8", "9", "Cancel", "0", "OK"]
                    delegate: Rectangle {
                        id: key
                        required property string modelData
                        objectName: "guestStaffKey-" + modelData
                        Layout.fillWidth: true
                        Layout.preferredHeight: g.unit * 2.8
                        radius: g.unit * 0.4
                        color: keyTap.pressed ? "#3a414f" : modelData === "OK" ? Ui.goDark : "#2a313d"
                        Text {
                            textFormat: Text.PlainText
                            anchors.centerIn: parent
                            text: key.modelData === "Cancel" ? qsTr("Cancel") : key.modelData === "OK" ? qsTr("OK") : key.modelData
                            color: "white"
                            font.pixelSize: g.unit * (key.modelData.length > 1 ? 0.9 : 1.3)
                        }
                        TapHandler {
                            id: keyTap
                            onTapped: {
                                if (key.modelData === "Cancel") {
                                    g.asking = false
                                    g.pin = ""
                                } else if (key.modelData === "OK") {
                                    const pin = g.pin
                                    g.pin = ""
                                    g.pos.backFromGuest(pin)
                                } else if (g.pin.length < 8) {
                                    g.pin += key.modelData
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}
