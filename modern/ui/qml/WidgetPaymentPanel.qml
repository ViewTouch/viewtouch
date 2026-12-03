import QtQuick
import QtQuick.Layouts

// Settlement summary: totals, payments applied (touch to select for Undo
// Payment), amount entered, and the balance or change.
Item {
    id: w
    property ZoneItem zone
    readonly property PosService pos: zone ? zone.pos : null
    readonly property color ink: zone.st.textColor ?? "white"
    readonly property string face: zone.st.font ?? Ui.font
    // On a phone, text at least 15 on the screen (ZoneItem.minText).
    readonly property real unit: Math.max(baseUnit, zone ? zone.minText(15) : 0)
    readonly property real baseUnit: Math.max(12, Math.min(zone.st.fontSize ?? 28, w.width * 0.05)) * zone.textScale
    readonly property var totals: pos ? pos.totals : ({})
    readonly property bool owing: (totals.balanceCents ?? 0) > 0

    component Line: RowLayout {
        property string name
        property string value
        property real size: w.unit
        property bool strong: false
        property color tint: w.ink
        Layout.fillWidth: true
        Text {
            textFormat: Text.PlainText
            Layout.fillWidth: true
            text: parent.name
            color: parent.tint
            font.family: w.face
            font.pixelSize: parent.size
            font.bold: parent.strong
            // Smaller before "…": "Balance due" stays whole on a narrow panel with big text.
            fontSizeMode: Text.HorizontalFit
            minimumPixelSize: Math.round(parent.size * 0.6)
            elide: Text.ElideRight
        }
        Text {
            textFormat: Text.PlainText
            text: parent.value
            color: parent.tint
            font.family: w.face
            font.pixelSize: parent.size
            font.bold: parent.strong
        }
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: w.unit * 0.8
        spacing: w.unit * 0.35

        Text {
            textFormat: Text.PlainText
            text: w.pos && w.pos.hasCheck ? w.pos.check.label + "  #" + w.pos.check.id : qsTr("No check open")
            color: w.ink
            font.family: w.face
            font.pixelSize: w.unit * 1.3
            font.bold: true
            Layout.fillWidth: true
            elide: Text.ElideRight
        }

        // Nothing to pay yet: what to do instead (the payment keys are dimmed).
        Text {
            objectName: "payNothingOpen"
            textFormat: Text.PlainText
            visible: !!w.pos && !w.pos.hasCheck
            text: qsTr("Start an order, or open a check from Tables or Checks, to take a payment.")
            color: Ui.textSoft
            font.family: w.face
            font.pixelSize: w.unit * 0.85
            wrapMode: Text.WordWrap
            Layout.fillWidth: true
        }

        ColumnLayout {
            visible: w.pos && w.pos.hasCheck
            Layout.fillWidth: true
            spacing: w.unit * 0.2

            Line { name: qsTr("Items"); value: w.totals.items ?? "" }
            Line { name: qsTr("Discount"); value: w.totals.discounts ?? ""; visible: w.totals.hasDiscount ?? false }
            Repeater {
                model: w.totals.taxLines ?? []
                delegate: Line {
                    required property var modelData
                    name: modelData.name
                    value: modelData.amount
                    size: w.unit * 0.8
                    tint: Ui.textSoft
                }
            }
            Rectangle { Layout.fillWidth: true; implicitHeight: 1; color: Ui.line }
            Line {
                visible: w.totals.hasGratuity ?? false
                name: qsTr("Gratuity %1%").arg(w.totals.gratuityPercent ?? 0)
                value: w.totals.gratuity ?? ""
            }
            Line { name: qsTr("Total"); value: w.totals.total ?? ""; strong: true; size: w.unit * 1.2 }
            Line { name: qsTr("Cash rounding"); value: w.totals.rounding ?? ""; visible: w.totals.hasRounding ?? false }
            Line {
                visible: w.totals.hasTips ?? false
                name: qsTr("Tips")
                value: w.totals.tips ?? ""
                tint: "#7ee2a8"
            }
            Line {
                visible: w.totals.hasSurcharges ?? false
                name: qsTr("Credit card surcharges")
                value: w.totals.surcharges ?? ""
            }
            Line {
                visible: w.totals.hasCashTip ?? false
                name: qsTr("Cash tip for %1").arg(w.totals.server || qsTr("the server"))
                value: w.totals.cashTip ?? ""
                tint: "#7ee2a8"
            }
        }

        Text {
            textFormat: Text.PlainText
            visible: w.pos && w.pos.payments.length > 0
            text: qsTr("Payments")
            color: Ui.muted
            font.family: w.face
            font.pixelSize: w.unit * 0.75
        }
        ListView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            model: w.pos ? w.pos.payments : []
            delegate: Rectangle {
                id: pay
                required property var modelData
                width: ListView.view.width
                height: Math.max(w.unit * 1.8, w.zone ? w.zone.touch(48) : 0)
                radius: 6
                color: modelData.selected ? Ui.accent : "transparent"
                TapHandler { onTapped: { if (TouchGuard.covered(point.scenePressPosition)) return; w.pos.selectedPayment = pay.modelData.id } }
                Line {
                    anchors.fill: parent
                    anchors.leftMargin: 8
                    anchors.rightMargin: 8
                    name: pay.modelData.name + (pay.modelData.tip ? qsTr("  + tip %1").arg(pay.modelData.tip) : "")
                          + (pay.modelData.surcharge ? qsTr("  + surcharge %1").arg(pay.modelData.surcharge) : "")
                    value: pay.modelData.amount
                }
            }
        }

        // Tips go on card payments: percentages, or the keypad amount.
        RowLayout {
            visible: (w.totals.hasCard ?? false) && w.zone.keyShown("tips")
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(w.unit * 2.4, w.zone ? w.zone.touch(48) : 0)
            Layout.fillHeight: false   // nested layouts fill by default
            spacing: w.unit * 0.3
            Text {
                textFormat: Text.PlainText
                text: w.zone.keyText("tips", qsTr("Tip"))
                color: w.ink
                font.family: w.face
                font.pixelSize: w.unit
            }
            Repeater {
                model: [15, 18, 20]
                delegate: WidgetKey {
                    required property int modelData
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    text: modelData + "%"
                    fontScale: 0.4
                    onClicked: w.pos.addTip(modelData)
                }
            }
            WidgetKey {
                Layout.fillWidth: true
                Layout.fillHeight: true
                text: w.pos && w.pos.entry !== "" ? w.pos.entryAmount : qsTr("Amount")
                fontScale: 0.34
                onClicked: w.pos.addTip(0)
            }
        }
        WidgetKey {
            visible: w.pos && w.pos.hasCheck && w.zone.keyShown("gratuity")
            Layout.fillWidth: true
            Layout.preferredHeight: Math.max(w.unit * 2, w.zone ? w.zone.touch(48) : 0)
            text: (w.totals.hasGratuity ?? false) ? qsTr("Remove gratuity")
                : w.zone.keyText("gratuity", qsTr("Add %1% gratuity").arg(w.totals.storeGratuityPercent ?? 18))
            fontScale: 0.4
            onClicked: w.pos.setGratuity((w.totals.hasGratuity ?? false) ? 0 : (w.totals.storeGratuityPercent ?? 18))
        }

        // Someone else's check (a host, a cashier): a cash tip the guest handed
        // over for the server, typed on the keypad; it's owed to the server.
        WidgetKey {
            objectName: "cashTip"
            readonly property bool typed: w.pos !== null && w.pos.entry !== ""
            visible: w.pos !== null && w.pos.hasCheck && !(w.totals.mine ?? true) && w.zone.keyShown("cashTip")
            Layout.fillWidth: true
            Layout.preferredHeight: w.unit * 2
            text: typed ? qsTr("Cash tip %1 for %2").arg(w.pos.entryAmount).arg(w.totals.server || qsTr("the server"))
                : (w.totals.hasCashTip ?? false) ? qsTr("Remove cash tip")
                : w.zone.keyText("cashTip", qsTr("Cash tip for %1 (type it, then here)").arg(w.totals.server || qsTr("the server")))
            fontScale: 0.34
            onClicked: w.pos.setCashTip()
        }

        // A bar tab's card on file: held, or one to hold.
        RowLayout {
            readonly property var check: w.pos && w.pos.hasCheck ? w.pos.check : ({})
            readonly property var hold: check.hold ?? ({})
            visible: !!hold.card || (!!check.tab && !!check.tabHold)
            Layout.fillWidth: true
            Layout.preferredHeight: w.unit * 2
            Layout.fillHeight: false
            spacing: w.unit * 0.3
            Text {
                textFormat: Text.PlainText
                Layout.fillWidth: true
                text: parent.hold.card ? qsTr("Card held: %1 · %2").arg(parent.hold.card).arg(parent.hold.amount)
                                       : qsTr("No card held for this tab")
                color: parent.hold.card ? "#7ee2a8" : Ui.warn
                font.family: w.face
                font.pixelSize: w.unit * 0.8
                elide: Text.ElideRight
            }
            WidgetKey {
                objectName: "cardOnFileKey"
                Layout.preferredWidth: w.unit * 9
                Layout.fillHeight: true
                text: qsTr("Card on File…")
                fontScale: 0.38
                onClicked: w.zone.controller.command("cardOnFile")
            }
        }

        Line {
            visible: w.pos && w.pos.entry !== ""
            name: qsTr("Amount entered")
            value: w.pos ? w.pos.entryAmount : ""
            tint: Ui.warn
        }

        // Dual pricing: the cash price beside the card price; and what a credit card adds.
        Rectangle {
            objectName: "dualPrices"
            visible: w.owing && !!w.totals.cashPrice
            Layout.fillWidth: true
            Layout.preferredHeight: w.unit * 2.2
            radius: 10
            color: "#1d2a1f"
            RowLayout {
                anchors.fill: parent
                anchors.margins: w.unit * 0.4
                Line {
                    Layout.fillWidth: true
                    name: qsTr("Cash price")
                    value: w.totals.cashPrice ?? ""
                    strong: true
                    tint: "#7ee2a8"
                }
                Item { Layout.preferredWidth: w.unit }
                Line {
                    Layout.fillWidth: true
                    name: qsTr("Card price")
                    value: w.totals.cardPrice ?? ""
                    strong: true
                }
            }
        }
        Text {
            textFormat: Text.PlainText
            objectName: "surchargeNotice"
            visible: w.owing && !!w.totals.surchargeNotice
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            text: w.totals.surchargeNotice ?? ""
            color: Ui.warn
            font.family: w.face
            font.pixelSize: w.unit * 0.75
        }

        Rectangle {
            visible: w.pos && w.pos.hasCheck
            Layout.fillWidth: true
            Layout.preferredHeight: w.unit * 3
            radius: 10
            // Owed: the one number that matters, calm (it isn't an error); paid: green.
            color: w.owing ? Qt.rgba(Ui.accent.r, Ui.accent.g, Ui.accent.b, 0.22) : "#173a26"
            border.color: w.owing ? Ui.accent : "transparent"
            border.width: 2
            Line {
                anchors.fill: parent
                anchors.margins: w.unit * 0.6
                name: w.owing ? qsTr("Balance due") : (w.totals.hasChange ? qsTr("Change") : qsTr("Paid in full"))
                value: w.owing ? (w.totals.balance ?? "") : (w.totals.hasChange ? w.totals.change : "")
                strong: true
                size: w.unit * 1.4
                tint: w.owing ? Ui.text : Ui.ok
            }
        }
    }
}
