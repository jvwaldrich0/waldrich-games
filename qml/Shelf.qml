// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// The last ones that were played, over all of them.
Item {
    id: shelf
    required property var app
    readonly property bool on: app.desk.view === "all" && app.desk.words === "" && app.desk.recent.length > 0 && app.desk.shown.count > 6
    readonly property int columns: Math.max(1, Math.min(3, Math.floor(width / Theme.px(250))))
    height: on ? row.y + row.height + 18 + Theme.px(16) : 0
    visible: on
    Text { x: 8; y: 2; textFormat: Text.PlainText; text: qsTr("Continue playing"); color: Theme.dim; font { pixelSize: Theme.px(12); weight: Font.DemiBold } }
    Row {
        id: row
        x: 8
        y: 8 + Theme.px(16)
        spacing: 12
        Repeater {
            model: shelf.on ? shelf.app.desk.recent.slice(0, shelf.columns) : []
            Rectangle {
                id: card
                required property string modelData
                readonly property var item: (shelf.app.desk.stamp, shelf.app.desk.now, shelf.app.desk.item(modelData))
                width: (shelf.width - 16 - 12 * (shelf.columns - 1)) / shelf.columns
                height: Theme.px(100)
                radius: 16
                color: area.containsMouse ? Theme.hover : Theme.card
                border.width: activeFocus ? 2 : 1
                border.color: activeFocus ? Theme.accent : Theme.edge
                activeFocusOnTab: true
                Keys.onReturnPressed: shelf.app.reveal(modelData)
                Accessible.role: Accessible.Button
                Accessible.name: item.name ?? ""
                Accessible.onPressAction: shelf.app.reveal(modelData)
                MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; acceptedButtons: Qt.LeftButton | Qt.RightButton; onClicked: mouse => mouse.button === Qt.RightButton ? shelf.app.about(card.modelData, mapToItem(null, mouse.x, mouse.y)) : shelf.app.reveal(card.modelData) }
                Cover { id: face; x: 9; y: 9; width: Theme.px(55); height: Theme.px(82); radius: 9; small: true; desk: shelf.app.desk; key: card.modelData; stamp: card.item.cover ?? 0; opacity: card.item.there === false ? 0.4 : 1 }
                Column {
                    anchors { left: face.right; leftMargin: 12; right: go.left; rightMargin: 6; verticalCenter: parent.verticalCenter }
                    spacing: 3
                    Text { width: parent.width; elide: Text.ElideRight; maximumLineCount: 2; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: card.item.name ?? ""; color: Theme.text; font { pixelSize: Theme.px(13); weight: Font.DemiBold } }
                    Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: card.item.running ? qsTr("Playing") : Say.ago(card.item.last) + (card.item.played > 59 ? "  ·  " + Say.time(card.item.played) : ""); color: card.item.running ? Theme.good : Theme.dim; font { pixelSize: Theme.px(11); features: ({ "tnum": 1 }) } }
                }
                Rectangle {
                    id: go
                    anchors { right: parent.right; rightMargin: 12; verticalCenter: parent.verticalCenter }
                    width: Theme.px(36)
                    height: width
                    radius: width / 2
                    opacity: card.item.there && !card.item.running && !card.item.starting ? 1 : 0.35
                    color: over.containsMouse ? Qt.lighter(Theme.accent, 1.1) : Theme.accent
                    Glyph { anchors.centerIn: parent; name: "play-arrow"; size: Theme.px(21); color: Theme.accentText }
                    MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; enabled: go.opacity === 1; onClicked: shelf.app.play(card.modelData) }
                }
            }
        }
    }
    Text { x: 8; y: row.y + row.height + 12; textFormat: Text.PlainText; text: qsTr("All games"); color: Theme.dim; font { pixelSize: Theme.px(12); weight: Font.DemiBold } }
}
