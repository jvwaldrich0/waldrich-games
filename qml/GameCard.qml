// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// A game in the grid.
Item {
    id: card
    required property var item
    required property int index
    property var app
    property Item grid
    readonly property bool current: GridView.isCurrentItem
    width: grid?.cellWidth ?? 0
    height: grid?.cellHeight ?? 0
    Accessible.role: Accessible.ListItem
    Accessible.name: item.name + ", " + state.text
    Accessible.onPressAction: app.reveal(item.key)
    Rectangle {
        anchors { fill: face; margins: -4 }
        radius: 17
        color: "transparent"
        border.width: 2.5
        border.color: Theme.accent
        visible: card.current && (card.grid?.activeFocus ?? false) || card.app.chosen === card.item.key
        opacity: card.current && card.grid.activeFocus ? 1 : 0.5
    }
    Cover {
        id: face
        x: 8
        y: 8
        width: card.width - 16
        height: Math.round(width * 1.5)
        radius: 13
        textScale: Desktop.textScale
        desk: card.app.desk
        key: card.item.key ?? ""
        stamp: card.item.cover ?? 0
        opacity: card.item.there ? 1 : 0.4
        scale: area.containsMouse ? 1.025 : 1
        Behavior on scale { NumberAnimation { duration: Theme.calm; easing.type: Easing.OutCubic } }
    }
    Rectangle {
        visible: card.item.running || card.item.starting
        anchors { left: face.left; top: face.top; margins: 8 }
        width: live.width + 16
        height: Theme.px(21)
        radius: height / 2
        color: "#d9101012"
        Text { id: live; anchors.centerIn: parent; textFormat: Text.PlainText; text: card.item.running ? qsTr("Playing") : qsTr("Starting…"); color: "#32d15a"; font { pixelSize: Theme.px(11); weight: Font.DemiBold } }
    }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            card.grid.currentIndex = card.index;
            card.grid.forceActiveFocus();
            mouse.button === Qt.RightButton ? card.app.about(card.item.key, mapToItem(null, mouse.x, mouse.y)) : card.app.reveal(card.item.key);
        }
        onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) card.app.play(card.item.key); }
    }
    Rectangle { // play at once
        id: go
        visible: opacity > 0
        opacity: area.containsMouse && card.item.there && !card.item.running && !card.item.starting ? 1 : 0
        Behavior on opacity { NumberAnimation { duration: Theme.quick } }
        anchors { right: face.right; bottom: face.bottom; margins: 9 }
        width: Theme.px(38)
        height: width
        radius: width / 2
        color: Theme.accent
        Glyph { anchors.centerIn: parent; name: "play-arrow"; size: Theme.px(22); color: Theme.accentText }
        TapHandler { onTapped: card.app.play(card.item.key); gesturePolicy: TapHandler.WithinBounds }
    }
    Glyph { visible: card.item.favourite === true; anchors { right: face.right; top: face.top; margins: 9 } name: "star"; size: Theme.px(17); color: "#ffd257" }
    Text { id: title; anchors { left: face.left; right: face.right; top: face.bottom; topMargin: 7; leftMargin: 2 } elide: Text.ElideRight; textFormat: Text.PlainText; text: card.item.name ?? ""; color: Theme.text; font { pixelSize: Theme.px(13); weight: Font.Medium } }
    Text { id: state; anchors { left: title.left; right: title.right; top: title.bottom; topMargin: 1 } elide: Text.ElideRight; textFormat: Text.PlainText; text: !card.item.there ? qsTr("Its disk isn't there") : !card.item.ready ? qsTr("Being downloaded or updated") : card.item.played > 59 ? Say.time(card.item.played) : card.item.last ? Say.ago(card.item.last) : qsTr("Never played"); color: Theme.dim; font { pixelSize: Theme.px(11); features: ({ "tnum": 1 }) } }
}
