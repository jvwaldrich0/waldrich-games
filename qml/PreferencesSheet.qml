// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick

Sheet {
    id: sheet
    required property var app
    readonly property var desk: app.desk
    readonly property var now: desk.now
    glyph: "settings"
    light: true
    cardWidth: Theme.px(500)
    title: qsTr("Preferences")
    subtitle: "Games " + Qt.application.version
    onAccepted: open = false
    onDismissed: app.rest()
    component Own: Toggle { // one of the service
        required property string name
        enabled: sheet.now.hold !== undefined
        on: sheet.now[name] === true
        onToggled: on => sheet.desk.choose(name, on)
    }
    Card {
        title: qsTr("While a game runs")
        Line { text: qsTr("Hold notices"); note: qsTr("Plasma keeps them for afterwards. Critical ones and the alarms of Waldrich Clock still come through."); Own { name: "hold"; label: qsTr("Hold notices") } }
        Line { text: qsTr("Keep the screen on"); note: qsTr("Only when the game doesn't do it itself."); Own { name: "awake"; label: qsTr("Keep the screen on") } }
        Line { visible: sheet.now.gamemode === true; text: "GameMode"; note: qsTr("Asks it to give the game more of the processor."); Own { name: "boost"; label: "GameMode" } }
        Line { visible: sheet.now.mangohud === true; text: "MangoHud"; note: qsTr("Numbers over the picture, for games that no launcher starts. In Steam, write “mangohud %command%” in the launch options."); Own { name: "overlay"; label: "MangoHud" } }
        Words { visible: sheet.now.hold === undefined; color: Theme.warning; text: qsTr("The service of Waldrich Games doesn't answer, so nothing of this happens.") }
        Words { visible: sheet.now.hold !== undefined && (!sheet.now.gamemode || !sheet.now.mangohud); text: qsTr("Not installed, and not needed: %1").arg([sheet.now.gamemode ? "" : "GameMode", sheet.now.mangohud ? "" : "MangoHud"].filter(t => t).join(", ")) }
    }
    Card {
        title: qsTr("This window, when you start a game")
        Flow {
            width: parent.width
            spacing: 6
            Repeater {
                model: [{ id: "minimize", name: qsTr("Minimize it") }, { id: "close", name: qsTr("Close it") }, { id: "stay", name: qsTr("Leave it") }]
                Chip { required property var modelData; enter: false; text: modelData.name; set: sheet.desk.choices.away === modelData.id; tint: Theme.accent; onClicked: sheet.desk.choose("away", modelData.id) }
            }
        }
        Words { text: qsTr("Minimized it does nothing at all, and it comes back when the game ends.") }
    }
    Card {
        title: qsTr("Covers")
        Line { text: qsTr("Download missing covers"); note: qsTr("From the shop of the game, which gets to know your internet address and the number of the game. Without this nothing goes to the network."); Toggle { label: qsTr("Download missing covers"); on: sheet.desk.choices.covers === true; onToggled: on => { sheet.desk.choose("covers", on); sheet.app.covers(); } } }
    }
    Card {
        title: qsTr("Game controller")
        Line { text: qsTr("Use this window with it"); note: sheet.app.pads ? qsTr("Connected now. A: open, B: back, Start: play, Y: favourite, X: menu, shoulders: next list.") : qsTr("None is connected."); Toggle { label: qsTr("Game controller"); on: sheet.desk.choices.pad === true; onToggled: on => sheet.desk.choose("pad", on) } }
    }
}
