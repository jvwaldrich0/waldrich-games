// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

// One game: starting it, what is known of it, and the ways to its launcher.
Rectangle {
    id: panel
    required property var app
    readonly property var desk: app.desk
    property string key
    property var it: ({})
    property var sizes: ({})
    property alias start: start
    readonly property string launcher: Say.launcher(it.source ?? "")
    signal closed
    radius: 18
    color: app.compact ? Theme.sheet : Theme.row
    border.color: Theme.edge
    function look(again) {
        const now = desk.about(key);
        if (now.key === undefined) {
            if (key !== "" && !desk.reading)
                closed();
            return;
        }
        it = now;
        if (again) {
            sizes = {};
            desk.measure(key);
            body.contentY = 0;
        }
    }
    onKeyChanged: if (key) look(true)
    Connections {
        target: panel.desk
        function onRead() { if (panel.key) panel.look(false); }
        function onNowChanged() { if (panel.key) panel.look(false); }
        function onMeasured(key, sizes) { if (key === panel.key) panel.sizes = sizes; }
    }
    MouseArea { anchors.fill: parent; acceptedButtons: Qt.AllButtons } // the window isn't moved from here
    Keys.onEscapePressed: closed()

    component Fact: Item {
        property string name
        property string value
        property string note
        visible: value !== ""
        width: parent?.width ?? 0
        height: Math.max(left.height, right.height)
        Column {
            id: left
            width: parent.width - right.width - 10
            Text { width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: parent.parent.name; color: Theme.dim; font.pixelSize: Theme.px(12) }
            Text { visible: text !== ""; width: parent.width; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: parent.parent.note; color: Theme.faint; font.pixelSize: Theme.px(11) }
        }
        Text { id: right; anchors.right: parent.right; width: Math.min(implicitWidth, parent.width * 0.62); wrapMode: Text.WrapAnywhere; horizontalAlignment: Text.AlignRight; textFormat: Text.PlainText; text: parent.value; color: Theme.text; font { pixelSize: Theme.px(12); weight: Font.Medium; features: ({ "tnum": 1 }) } }
    }
    component Way: Rectangle { // something to do or to open
        id: way
        property string glyph
        property string name
        property string note
        property bool danger: false
        signal chosen
        width: parent?.width ?? 0
        height: words.height + 16
        radius: 11
        color: over.containsMouse ? Theme.hover : Theme.action
        border.width: activeFocus ? 2 : 0
        border.color: Theme.accent
        activeFocusOnTab: true
        Accessible.role: Accessible.Button
        Accessible.name: name
        Accessible.onPressAction: chosen()
        Keys.onReturnPressed: chosen()
        Keys.onSpacePressed: chosen()
        Glyph { x: 11; anchors.verticalCenter: parent.verticalCenter; size: Theme.px(16); name: way.glyph; color: way.danger ? Theme.danger : Theme.dim }
        Column {
            id: words
            anchors { left: parent.left; leftMargin: 21 + Theme.px(16); right: parent.right; rightMargin: 10; verticalCenter: parent.verticalCenter }
            Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: way.name; color: way.danger ? Theme.danger : Theme.text; font.pixelSize: Theme.px(12) }
            Text { visible: text !== ""; width: parent.width; elide: way.note.startsWith("/") ? Text.ElideMiddle : Text.ElideNone; wrapMode: way.note.startsWith("/") ? Text.NoWrap : Text.WordWrap; textFormat: Text.PlainText; text: way.note; color: Theme.dim; font.pixelSize: Theme.px(11) }
        }
        MouseArea { id: over; anchors.fill: parent; hoverEnabled: true; onClicked: way.chosen() }
    }

    Flickable {
        id: body
        anchors { fill: parent; margins: 1 }
        contentHeight: column.height + 32
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        // the keyboard is always in sight
        readonly property Item typing: Window.activeFocusItem
        onTypingChanged: {
            for (let i = typing; i; i = i.parent)
                if (i === column) {
                    const top = typing.mapToItem(column, 0, 0).y;
                    contentY = Math.max(0, Math.min(Math.max(0, contentHeight - height), Math.max(top + typing.height + 28 - height, Math.min(contentY, top - 12))));
                    return;
                }
        }
        Column {
            id: column
            x: 16
            y: 16
            width: body.width - 32
            spacing: 12
            Item {
                width: parent.width
                height: face.height
                Cover { id: face; width: Theme.px(96); height: Theme.px(144); radius: 12; textScale: Desktop.textScale; desk: panel.desk; key: panel.it.key ?? ""; stamp: panel.it.cover ?? 0; opacity: panel.it.there === false ? 0.4 : 1 }
                Column {
                    anchors { left: face.right; leftMargin: 14; right: parent.right; top: parent.top; topMargin: 2 + Theme.px(28) }
                    spacing: 4
                    Text { width: parent.width; wrapMode: Text.Wrap; maximumLineCount: 4; elide: Text.ElideRight; textFormat: Text.PlainText; text: panel.it.name ?? ""; color: Theme.text; font { pixelSize: Theme.px(17); weight: Font.DemiBold } }
                    Text { width: parent.width; elide: Text.ElideRight; textFormat: Text.PlainText; text: Say.source(panel.it.source ?? "") + (panel.it.shortcut ? "  ·  " + qsTr("shortcut") : ""); color: Theme.dim; font.pixelSize: Theme.px(12) }
                }
                Row {
                    anchors { right: parent.right; rightMargin: -6; top: parent.top; topMargin: -6 }
                    GlyphButton { glyph: "star"; tint: panel.it.favourite ? (Theme.dark ? "#ffd257" : "#c98a00") : Theme.dim; label: panel.it.favourite ? qsTr("No favourite any more") : qsTr("Make it a favourite"); onClicked: panel.desk.favourite(panel.key, !panel.it.favourite) }
                    GlyphButton { glyph: "more-vert"; label: qsTr("More"); onClicked: panel.app.about(panel.key, mapToItem(null, 0, 30)) }
                    GlyphButton { glyph: "close"; label: qsTr("Close"); onClicked: panel.closed() }
                }
            }
            PillButton {
                id: start
                width: parent.width
                implicitHeight: Theme.px(40)
                primary: true
                enabled: panel.it.startable === true && !panel.it.running && !panel.it.starting
                glyph: panel.it.running || panel.it.starting ? "" : "play-arrow"
                text: panel.it.running ? qsTr("Playing") : panel.it.starting ? qsTr("Starting…") : qsTr("Play")
                onClicked: panel.app.play(panel.key)
            }
            Words { visible: text !== ""; text: panel.it.there === false ? (panel.it.source === "own" ? qsTr("Its program isn't where it was.") : qsTr("The disk that it is on isn't there.")) : panel.it.startable === false ? qsTr("%1 isn't installed any more, and only it can start this game.").arg(panel.launcher) : panel.it.ready === false ? qsTr("%1 is still downloading or updating it.").arg(panel.launcher) : "" }
            Column {
                width: parent.width
                spacing: 8
                topPadding: 4
                Fact { name: qsTr("Last played"); value: Say.ago(panel.it.last) }
                Fact { name: qsTr("Time played"); note: panel.it.counted >= 0 ? qsTr("Counted by %1").arg(panel.launcher) : ""; value: panel.it.counted >= 0 ? Say.time(panel.it.counted) : "" }
                Fact { name: panel.it.counted >= 0 ? qsTr("Counted here") : qsTr("Time played"); note: panel.it.counted >= 0 ? qsTr("The same hours again, since you have Waldrich Games") : qsTr("Counted here. %1 doesn't count.").arg(panel.launcher); value: panel.it.own > 0 || panel.it.counted < 0 ? Say.time(panel.it.own) : "" }
                Rectangle { width: parent.width; height: 1; color: Theme.line }
                Fact { name: qsTr("Game"); value: panel.sizes.folder >= 0 ? Say.bytes(panel.sizes.folder) : "" }
                Fact { name: panel.it.source === "flatpak" ? qsTr("Its data") : qsTr("Prefix"); note: panel.it.shared ? qsTr("Other games are in it too") : panel.it.source === "flatpak" ? "" : qsTr("Windows for this game, often with your saves"); value: panel.sizes.prefix >= 0 ? Say.bytes(panel.sizes.prefix) : "" }
                Fact { name: qsTr("Prepared shaders"); value: panel.sizes.shaders >= 0 ? Say.bytes(panel.sizes.shaders) : "" }
                Fact { name: panel.it.source === "steam" ? "Proton" : "Wine"; value: panel.it.proton ?? "" }
                Fact { name: qsTr("Launch options"); value: panel.it.options ?? "" }
            }
            Column {
                width: parent.width
                spacing: 6
                Way { visible: !!panel.it.folder; glyph: "folder-open"; name: qsTr("Open its folder"); note: panel.it.folder ?? ""; onChosen: panel.desk.open(panel.it.folder) }
                Way { visible: !!panel.it.prefix; glyph: "folder-open"; name: panel.it.source === "flatpak" ? qsTr("Open its data") : qsTr("Open its prefix"); note: panel.it.prefix ?? ""; onChosen: panel.desk.open(panel.it.prefix) }
                Way { visible: panel.it["can-properties"] === true; glyph: "tune"; name: qsTr("Proton and launch options"); note: qsTr("Opens the properties in Steam, where they are changed"); onChosen: panel.desk.ask(panel.key, "properties") }
                Way { visible: panel.it["can-launcher"] === true; glyph: "open-in-new"; name: panel.it.source === "steam" ? qsTr("Show in Steam") : qsTr("Open %1").arg(panel.launcher); onChosen: panel.desk.ask(panel.key, "launcher") }
                Way { visible: panel.it.source === "own"; glyph: "edit"; name: qsTr("Change this entry"); onChosen: panel.app.edit(panel.it) }
                Way { visible: panel.it["can-uninstall"] === true; danger: true; glyph: "delete"; name: qsTr("Uninstall…"); onChosen: panel.app.uninstall(panel.it) }
            }
        }
    }
    Thumb { list: body; x: panel.width - 8 }
}
