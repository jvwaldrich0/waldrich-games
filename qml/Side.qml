// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// What there is, by where it comes from, and what runs now.
Item {
    id: side
    required property var app
    readonly property var desk: app.desk

    component Entry: Rectangle {
        id: entry
        required property var modelData
        readonly property bool on: side.desk.view === modelData.id
        width: parent?.width ?? 0
        height: Theme.px(32)
        radius: 10
        color: on ? Qt.alpha(Theme.accent, Theme.dark ? 0.24 : 0.16) : area.containsMouse ? Theme.hover : "transparent"
        Behavior on color { ColorAnimation { duration: Theme.quick } }
        border.width: activeFocus ? 2 : 0
        border.color: Theme.accent
        activeFocusOnTab: true
        Accessible.role: Accessible.ListItem
        Accessible.name: modelData.name
        Accessible.onPressAction: side.app.go(modelData.id)
        Keys.onReturnPressed: side.app.go(modelData.id)
        Keys.onSpacePressed: side.app.go(modelData.id)
        Glyph { x: 10; anchors.verticalCenter: parent.verticalCenter; size: Theme.px(17); name: entry.modelData.glyph; color: entry.on ? Theme.accent : Theme.dim }
        Text { textFormat: Text.PlainText; anchors { left: parent.left; leftMargin: 19 + Theme.px(17); right: number.left; rightMargin: 6; verticalCenter: parent.verticalCenter } elide: Text.ElideRight; text: entry.modelData.name; color: Theme.text; font { pixelSize: Theme.px(13); weight: entry.on ? Font.DemiBold : Font.Normal } }
        Text { id: number; textFormat: Text.PlainText; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } text: entry.modelData.count || ""; color: Theme.dim; font { pixelSize: Theme.px(11); features: ({ "tnum": 1 }) } }
        MouseArea { id: area; anchors.fill: parent; hoverEnabled: true; onClicked: side.app.go(entry.modelData.id) }
    }
    Flickable {
        id: list
        anchors { left: parent.left; right: parent.right; top: parent.top; bottom: foot.top; topMargin: 32 + Theme.px(14); leftMargin: 8; rightMargin: 8; bottomMargin: 8 }
        contentHeight: all.height
        clip: contentHeight > height
        interactive: clip
        boundsBehavior: Flickable.StopAtBounds
        Column {
            id: all
            width: parent.width
            spacing: 2
            Repeater { model: side.app.views; Entry { Component.onCompleted: if (modelData.line) height = 32 } }
        }
    }
    Column {
        id: foot
        anchors { left: parent.left; right: parent.right; bottom: parent.bottom; margins: 10 }
        spacing: 8
        Rectangle {
            id: now
            readonly property var game: side.app.running
            visible: game !== null
            width: parent.width
            height: Theme.px(54)
            radius: 14
            color: over.containsMouse ? Theme.hover : Theme.card
            border.color: Theme.edge
            Accessible.role: Accessible.Button
            Accessible.name: qsTr("Now playing: %1").arg(title.text)
            Accessible.onPressAction: side.app.reveal(game.key)
            Cover { id: face; x: 9; anchors.verticalCenter: parent.verticalCenter; width: Theme.px(26); height: Theme.px(36); radius: 6; small: true; desk: side.desk; key: now.game?.key ?? "" }
            Column {
                anchors { left: face.right; leftMargin: 9; right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
                spacing: 1
                Text { id: title; width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: now.game?.name || qsTr("A hidden game"); color: Theme.text; font { pixelSize: Theme.px(12); weight: Font.DemiBold } }
                Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: !now.game ? "" : now.game.from === undefined ? qsTr("Starting…") : qsTr("Playing for %1").arg(Say.time(side.app.elapsed)); color: Theme.good; font { pixelSize: Theme.px(11); features: ({ "tnum": 1 }) } }
            }
            MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; onClicked: side.app.reveal(now.game.key) }
        }
        Line {
            x: 8
            width: parent.width - 14
            text: qsTr("Hold notices")
            note: side.desk.now.holding ? qsTr("Held until the game ends") : side.desk.now.revoked ? qsTr("Let through for this game") : qsTr("While a game runs")
            Toggle { enabled: side.desk.now.hold !== undefined; label: qsTr("Hold notices"); on: side.desk.now.hold === true; onToggled: on => side.desk.choose("hold", on) }
        }
    }
}
