// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// A game in the list.
Item {
    id: row
    required property var item
    required property int index
    property var app
    property Item list
    readonly property bool wide: width > Theme.px(620)
    width: list?.width ?? 0
    height: Theme.px(58)
    Accessible.role: Accessible.ListItem
    Accessible.name: item.name + ", " + Say.source(item.source)
    Accessible.onPressAction: app.reveal(item.key)
    Rectangle { anchors { fill: parent; topMargin: 1; bottomMargin: 1 } radius: 13; color: row.app.chosen === row.item.key ? Qt.alpha(Theme.accent, 0.16) : area.containsMouse ? Theme.hover : "transparent"; border.width: row.ListView.isCurrentItem && (row.list?.activeFocus ?? false) ? 2 : 0; border.color: Theme.accent }
    MouseArea {
        id: area
        anchors.fill: parent
        hoverEnabled: true
        acceptedButtons: Qt.LeftButton | Qt.RightButton
        onClicked: mouse => {
            row.list.currentIndex = row.index;
            row.list.forceActiveFocus();
            mouse.button === Qt.RightButton ? row.app.about(row.item.key, mapToItem(null, mouse.x, mouse.y)) : row.app.reveal(row.item.key);
        }
        onDoubleClicked: mouse => { if (mouse.button === Qt.LeftButton) row.app.play(row.item.key); }
    }
    Cover { id: face; x: 9; anchors.verticalCenter: parent.verticalCenter; width: Theme.px(30); height: Theme.px(44); radius: 6; small: true; desk: row.app.desk; key: row.item.key ?? ""; stamp: row.item.cover ?? 0; opacity: row.item.there ? 1 : 0.4 }
    Column {
        anchors { left: face.right; leftMargin: 12; right: numbers.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
        spacing: 2
        Row {
            width: parent.width
            spacing: 6
            Text { width: Math.min(implicitWidth, parent.width - (star.visible ? 7 + Theme.px(13) : 0)); elide: Text.ElideRight; textFormat: Text.PlainText; text: row.item.name ?? ""; color: Theme.text; font { pixelSize: Theme.px(13); weight: Font.Medium } }
            Glyph { id: star; visible: row.item.favourite === true; anchors.verticalCenter: parent.verticalCenter; name: "star"; size: Theme.px(13); color: Theme.dark ? "#ffd257" : "#c98a00" }
        }
        Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: row.item.running ? qsTr("Playing") : row.item.starting ? qsTr("Starting…") : !row.item.there ? qsTr("Its disk isn't there") : !row.item.ready ? qsTr("Being downloaded or updated") : Say.source(row.item.source); color: row.item.running || row.item.starting ? Theme.good : Theme.dim; font.pixelSize: Theme.px(11) }
    }
    Row {
        id: numbers
        anchors { right: go.left; rightMargin: 10; verticalCenter: parent.verticalCenter }
        component Cell: Text { horizontalAlignment: Text.AlignRight; elide: Text.ElideRight; textFormat: Text.PlainText; color: Theme.dim; font { pixelSize: Theme.px(12); features: ({ "tnum": 1 }) } }
        Cell { width: Theme.px(96); text: row.item.played > 59 ? Say.time(row.item.played) : "" }
        Cell { visible: row.wide; width: Theme.px(110); text: Say.ago(row.item.last) }
        Cell { visible: row.wide; width: Theme.px(84); text: row.item.size > 0 ? Say.bytes(row.item.size) : "" }
    }
    GlyphButton { id: go; anchors { right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter } activeFocusOnTab: false; enabled: row.item.there === true && !row.item.running; opacity: enabled ? 1 : 0.3; glyph: "play-arrow"; size: Theme.px(20); tint: Theme.accent; label: qsTr("Play"); onClicked: row.app.play(row.item.key) }
}
