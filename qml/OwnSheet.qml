// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Dialogs

// A game that no launcher knows.
Sheet {
    id: sheet
    required property var app
    property var was: ({})
    readonly property bool old: !!was.id
    property string wrong
    glyph: "sports-esports"
    title: old ? qsTr("Change this entry") : qsTr("Add a game")
    subtitle: qsTr("Something that no launcher knows")
    first: name.input
    onDismissed: app.rest()
    onAccepted: save()
    function begin(it) {
        was = it ?? {};
        name.text = was.name ?? "";
        program.text = was.program ?? "";
        words.text = was.arguments ?? "";
        folder.text = was.start ?? "";
        wrong = "";
        open = true;
    }
    function save() {
        if (!open) // Enter comes from the line and from the sheet
            return;
        const bad = app.desk.put({ id: was.id ?? "", name: name.text, program: program.text, arguments: words.text, folder: folder.text });
        wrong = ({ "": "", name: qsTr("It needs a name."), program: qsTr("Choose a program that can be started, or a Windows program (.exe)."), wine: qsTr("Windows programs need Wine, which isn't installed. Lutris, Bottles, Heroic or Steam bring their own."), arguments: qsTr("A quote is left open in the options."), folder: qsTr("The folder to start in isn't there."), shelf: qsTr("It can't be written. Look at ~/.local/share/waldrich-games.") })[bad] ?? bad;
        if (bad)
            return;
        open = false;
        app.rest();
    }
    TextBox { id: name; width: parent.width; label: qsTr("Name"); onAccepted: sheet.save() }
    TextBox {
        id: program
        width: parent.width
        label: qsTr("Program")
        room: 2 + Theme.px(28)
        onAccepted: sheet.save()
        GlyphButton { anchors { right: parent.right; rightMargin: 6; verticalCenter: parent.verticalCenter } glyph: "folder-open"; label: qsTr("Choose"); onClicked: { files.active = true; files.item.open(); } }
    }
    TextBox { id: words; width: parent.width; label: qsTr("Options"); hint: qsTr("None"); onAccepted: sheet.save() }
    TextBox { id: folder; width: parent.width; label: qsTr("Start in"); hint: qsTr("The folder of the program"); onAccepted: sheet.save() }
    Words { visible: sheet.wrong !== ""; color: Theme.danger; text: sheet.wrong; Accessible.role: Accessible.AlertMessage; Accessible.name: text }
    Words { text: qsTr("It is started just as you write it here, without a shell. Its files are never changed.") }
    Loader {
        id: files
        active: false
        sourceComponent: FileDialog {
            title: qsTr("Choose the program of the game")
            onAccepted: {
                program.text = sheet.app.local(selectedFile);
                if (!name.text)
                    name.text = program.text.replace(/.*\//, "").replace(/\.[A-Za-z0-9_]{1,8}$/, "");
            }
        }
    }
    buttons: [
        PillButton { primary: true; text: sheet.old ? qsTr("Save") : qsTr("Add"); onClicked: sheet.save() },
        PillButton { text: qsTr("Cancel"); onClicked: sheet.dismiss() },
        PillButton { visible: sheet.old; danger: true; text: qsTr("Remove this entry"); onClicked: { sheet.open = false; sheet.app.desk.drop("own:" + sheet.was.id); sheet.app.rest(); } }
    ]
}
