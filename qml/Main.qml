// SPDX-License-Identifier: GPL-3.0-or-later
import QtQuick
import QtQuick.Dialogs
import QtQuick.Window

Window {
    id: window
    required property var desk // Desk
    readonly property bool filled: visibility === Window.Maximized || visibility === Window.FullScreen
    readonly property bool compact: width < Theme.px(860) // without a side, and a game covers the list
    readonly property int sideWidth: compact ? 0 : Theme.px(210)
    readonly property bool sheetOpen: [question, picker, preferences, own].some(s => s.open)
    readonly property bool covered: compact && chosen !== ""
    readonly property var views: {
        const n = desk.counts, all = [{ id: "all", name: qsTr("All games"), glyph: "grid-view", count: n.all }, { id: "recent", name: qsTr("Recently played"), glyph: "history", count: n.recent }, { id: "favourites", name: qsTr("Favourites"), glyph: "star", count: n.favourites }];
        for (const s of desk.sources)
            all.push({ id: s.id, name: Say.source(s.id), glyph: ({ flatpak: "extension", desktop: "computer", own: "add" })[s.id] ?? "sports-esports", count: s.count });
        if (n.hidden || desk.view === "hidden")
            all.push({ id: "hidden", name: qsTr("Hidden"), glyph: "visibility-off", count: n.hidden });
        return all;
    }
    readonly property var running: desk.now.running?.[0] ?? desk.now.starting?.[0] ?? null
    property int elapsed: 0
    property string chosen
    property bool mine: false // a game was started from here a moment ago
    property bool left: false // and the window went away for it
    property int coverRound: 0
    readonly property int pads: pad.count
    readonly property var orders: [{ id: "last", name: qsTr("Last played") }, { id: "name", name: qsTr("Name") }, { id: "time", name: qsTr("Time played") }, { id: "size", name: qsTr("Size") }]
    property alias finder: finder
    readonly property Item sight: loader.item

    flags: Qt.Window | Qt.FramelessWindowHint
    color: "transparent"
    title: (views.find(v => v.id === desk.view)?.name ?? "") + " — Games"
    width: 1160
    height: 760
    minimumWidth: Math.max(380, Theme.px(380))
    minimumHeight: Math.max(480, Math.min(Theme.px(480), Screen.desktopAvailableHeight * 0.9))
    visible: true

    function back() { // to the eyes
        left = false;
        if (Qt.platform.pluginName.startsWith("wayland") && !eye.open)
            hide(); // there a program can minimize its window, but not undo that: a new one is shown
        filledBefore ? showMaximized() : visibility === Window.FullScreen ? show() : showNormal();
    }
    function come(wanted) {
        back();
        raise();
        requestActivate();
        if (views.some(v => v.id === wanted))
            go(wanted);
        else if (wanted && desk.item(wanted).key)
            reveal(wanted);
    }
    function go(where) {
        if (compact)
            chosen = "";
        if (where !== desk.view) {
            desk.view = where;
            sight.positionViewAtBeginning();
            sight.currentIndex = 0;
            turn.restart();
        }
        Qt.callLater(rest);
    }
    function step(by) { const at = views.findIndex(v => v.id === desk.view); go(views[(at + by + views.length) % views.length].id); }
    function rest() { covered ? details.start.forceActiveFocus() : (sight ?? stage).forceActiveFocus(); }
    function toast(text, glyph, action, run) { note.show(text, glyph, action, run); }
    function menu(all, at) { picker.show(all, -1, i => all[i].act(), at); }
    function reveal(key) { chosen = key; Qt.callLater(() => details.start.forceActiveFocus()); }
    function play(key) { mine = true; settle.restart(); desk.play(key); }
    function local(url) { return desk.local(url); }
    function edit(it) { own.begin(it); }
    function covers() { ++coverRound; }
    function current() { return chosen && (details.activeFocus || covered) ? chosen : sight?.count ? desk.shown.key(sight.currentIndex) : ""; }
    function star(key) { if (key) { const on = !desk.item(key).favourite; desk.favourite(key, on); toast(on ? qsTr("A favourite now") : qsTr("No favourite any more"), "star"); } }
    function hideIt(key) {
        const on = !desk.item(key).hidden, name = desk.item(key).name;
        chosen = "";
        desk.hide(key, on);
        toast(on ? qsTr("%1 is hidden").arg(name) : qsTr("%1 is shown again").arg(name), on ? "visibility-off" : "visibility", qsTr("Undo"), () => desk.hide(key, !on));
        rest();
    }
    function about(key, at) { // the menu of a game
        const it = desk.about(key), all = [];
        if (it.key === undefined)
            return;
        all.push({ name: qsTr("Play"), glyph: "play-arrow", symbol: "Ctrl+↵", off: !it.startable || it.running, act: () => play(key) });
        all.push({ name: qsTr("Details"), glyph: "info", symbol: "↵", act: () => reveal(key) });
        all.push({ name: it.favourite ? qsTr("No favourite any more") : qsTr("Make it a favourite"), glyph: "star", symbol: "Ctrl+D", line: true, act: () => star(key) });
        all.push({ name: qsTr("Choose a cover"), glyph: "image", act: () => { picture.key = key; picture.active = true; picture.item.open(); } });
        if (it.chosen)
            all.push({ name: qsTr("Forget the chosen cover"), glyph: "refresh", act: () => desk.setCover(key, "") });
        all.push({ name: it.hidden ? qsTr("Show it again") : qsTr("Hide it"), glyph: it.hidden ? "visibility" : "visibility-off", symbol: "Ctrl+H", act: () => hideIt(key) });
        if (it.folder)
            all.push({ name: qsTr("Open its folder"), glyph: "folder-open", line: true, act: () => desk.open(it.folder) });
        if (it["can-properties"])
            all.push({ name: qsTr("Proton and launch options"), glyph: "tune", act: () => desk.ask(key, "properties") });
        if (it.source === "own")
            all.push({ name: qsTr("Change this entry"), glyph: "edit", act: () => edit(it) });
        if (it["can-uninstall"])
            all.push({ name: qsTr("Uninstall…"), glyph: "delete", danger: true, line: true, act: () => uninstall(it) });
        menu(all, at);
    }
    function uninstall(it) {
        const launcher = Say.launcher(it.source), all = [];
        const saves = qsTr("What you saved in the game may go with it: many games keep it in their folder or in their prefix. Copy it first if you want to be sure.");
        if (it.source === "steam")
            all.push({ name: it.shortcut ? qsTr("Show it in Steam") : qsTr("Ask Steam to uninstall it"), note: it.shortcut ? qsTr("It is only a shortcut there. Its files stay.") : qsTr("Steam asks you once more"), glyph: "delete", danger: true, act: () => desk.ask(it.key, "uninstall") });
        else
            all.push({ name: qsTr("Open %1").arg(launcher), note: qsTr("It is uninstalled there, from its page"), glyph: "open-in-new", act: () => desk.ask(it.key, "uninstall") });
        if (it.prefix)
            all.push({ name: qsTr("Look into its prefix first"), note: it.prefix, glyph: "folder-open", act: () => desk.open(it.prefix) });
        else if (it.folder)
            all.push({ name: qsTr("Look into its folder first"), note: it.folder, glyph: "folder-open", act: () => desk.open(it.folder) });
        question.ask(qsTr("Uninstall %1?").arg(it.name), qsTr("Waldrich Games deletes nothing itself.") + (it.shortcut ? "" : " " + saves), all, "warning");
    }
    function order(at) { picker.show(orders, orders.findIndex(o => o.id === desk.choices.order), i => desk.choose("order", orders[i].id), at, qsTr("Sort by")); }
    function type(event) { finder.type(event); }
    function tick() { elapsed = running?.from === undefined ? 0 : Math.max(0, (desk.clock() - running.from) / 1000); }
    onRunningChanged: tick()
    property string at // the current game: it stays that when the order changes
    function keep() { const i = desk.shown.find(at); if (sight && i >= 0 && i !== sight.currentIndex) sight.currentIndex = i; }

    Timer { interval: 20000; repeat: true; running: eye.open && desk.playing; triggeredOnStart: true; onTriggered: window.tick() }
    Timer { id: settle; interval: 90000; onTriggered: window.mine = false }
    Binding { target: window.desk; property: "awake"; value: eye.open }
    Connections { target: window.sight; function onCurrentIndexChanged() { window.at = window.desk.shown.key(window.sight.currentIndex); } }
    Connections {
        target: window.desk
        function onRead() { window.keep(); }
        function onBegan() {
            if (!window.mine)
                return;
            window.mine = false;
            if (window.desk.choices.away === "close")
                window.close();
            else if (window.desk.choices.away === "minimize" && eye.open) {
                window.left = true;
                window.showMinimized();
            }
        }
        function onEnded() {
            if (window.left && !eye.open)
                window.back();
            window.left = false;
        }
        function onSaid(word) {
            window.mine = false;
            window.toast(({ unknown: qsTr("It isn't installed any more."), away: qsTr("The disk of this game isn't there."), launcher: qsTr("Its launcher isn't installed any more."), running: qsTr("It runs already."), failed: qsTr("It couldn't be started. The journal of systemd says why."), service: qsTr("The service of Waldrich Games doesn't answer, so nothing can be started."), shelf: qsTr("It can't be written. Look at ~/.local/share/waldrich-games."), picture: qsTr("This isn't a picture that can be used: JPEG, PNG or WebP."), folder: qsTr("This folder isn't there any more.") })[word] ?? word, "error");
        }
    }
    property bool filledBefore: false
    onVisibilityChanged: if (visibility !== Window.Minimized && visibility !== Window.Hidden) filledBefore = visibility === Window.Maximized
    Eye { id: eye; window: window }
    Pad {
        id: pad
        window: window
        on: window.active && eye.open && window.desk.choices.pad === true
        onPressed: what => {
            if (window.sheetOpen)
                return;
            what === "play" ? window.play(window.current()) : what === "favourite" ? window.star(window.current()) : what === "menu" ? window.about(window.current(), Qt.point(window.width / 2 - 120, window.height / 3)) : window.step(what === "next" ? 1 : -1);
        }
    }
    Frame { id: frame; window: window; radius: 12 }
    Component.onCompleted: Qt.callLater(rest)

    component Key: Shortcut { enabled: !window.sheetOpen }
    Shortcut { sequences: [StandardKey.Quit, StandardKey.Close]; onActivated: window.close() }
    Key { sequences: [StandardKey.Find]; onActivated: finder.input.forceActiveFocus() }
    Key { sequence: "F5"; onActivated: window.desk.refresh() }
    Key { sequences: ["Ctrl+Return", "Ctrl+Enter"]; onActivated: { const key = window.current(); if (key) window.play(key); } }
    Key { sequence: "Ctrl+D"; onActivated: window.star(window.current()) }
    Key { sequence: "Ctrl+H"; onActivated: { const key = window.current(); if (key) window.hideIt(key); } }
    Key { sequences: [StandardKey.New]; onActivated: own.begin() }
    Key { sequence: "Ctrl+,"; onActivated: preferences.open = true }
    Key { sequence: "Ctrl+1"; onActivated: window.desk.choose("list", false) }
    Key { sequence: "Ctrl+2"; onActivated: window.desk.choose("list", true) }
    Key { sequence: "Ctrl+PgUp"; onActivated: window.step(-1) }
    Key { sequence: "Ctrl+PgDown"; onActivated: window.step(1) }
    Key { sequences: ["Menu", "Shift+F10"]; onActivated: { const key = window.current(); if (key) window.about(key, Qt.point(window.width / 2 - 120, window.height / 3)); } }

    Rectangle {
        anchors.fill: parent
        radius: window.filled ? 0 : 12
        color: Theme.glass(frame.blur)
        border.width: window.filled ? 0 : 1
        border.color: Theme.dark ? Qt.rgba(1, 1, 1, 0.13) : Qt.rgba(0, 0, 0, 0.1)
    }
    Rectangle {
        visible: !window.compact
        anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: window.filled ? 0 : 1 }
        width: window.sideWidth - 1
        topLeftRadius: window.filled ? 0 : 11
        bottomLeftRadius: topLeftRadius
        color: Theme.side()
        Rectangle { anchors.right: parent.right; width: 1; height: parent.height; color: Theme.line }
    }
    MouseArea { // any empty spot moves the window
        anchors.fill: parent
        property point from
        onPressed: mouse => { from = Qt.point(mouse.x, mouse.y); }
        onPositionChanged: mouse => {
            if (pressed && Math.hypot(mouse.x - from.x, mouse.y - from.y) > 5)
                window.startSystemMove();
        }
        onDoubleClicked: mouse => {
            if (mouse.y < Theme.px(48))
                window.filled ? window.showNormal() : window.showMaximized();
        }
    }
    Side { visible: !window.compact; enabled: !window.sheetOpen; width: window.sideWidth; height: parent.height; app: window }

    Item {
        id: main
        enabled: !window.sheetOpen // or Tab would leave the sheet
        anchors { fill: parent; leftMargin: window.compact ? 12 : window.sideWidth + 12; rightMargin: window.compact ? 12 : 16; topMargin: 12; bottomMargin: window.compact ? 12 : 16 }
        Item {
            id: head
            width: parent.width
            height: window.compact ? finder.y + finder.height : Theme.px(34)
            Text { visible: !window.compact; textFormat: Text.PlainText; x: 4; height: Theme.px(34); verticalAlignment: Text.AlignVCenter; width: Math.max(0, finder.x - 16); elide: Text.ElideRight; text: window.views.find(v => v.id === window.desk.view)?.name ?? ""; color: Theme.text; font { pixelSize: Theme.px(19); weight: Font.DemiBold } }
            Chip { // instead of the side
                id: where
                visible: window.compact
                x: 72
                y: 2
                text: window.views.find(v => v.id === window.desk.view)?.name ?? ""
                glyph: window.views.find(v => v.id === window.desk.view)?.glyph ?? ""
                onClicked: picker.show(window.views.map(v => ({ name: v.name, glyph: v.glyph, symbol: String(v.count || "") })), window.views.findIndex(v => v.id === window.desk.view), i => window.go(window.views[i].id), mapToItem(null, 0, height + 4))
            }
            Finder {
                id: finder
                desk: window.desk
                list: window.sight ?? stage
                y: window.compact ? 10 + Theme.px(28) : -1
                width: window.compact ? parent.width : Math.min(Theme.px(260), parent.width - Theme.px(340))
                anchors { right: window.compact ? parent.right : corner.left; rightMargin: window.compact ? 0 : 10 }
            }
            Row {
                id: corner
                anchors.right: parent.right
                y: 1
                spacing: 2
                component Button: GlyphButton { width: Theme.px(32); height: width }
                Button { glyph: "tune"; label: qsTr("Sort by"); onClicked: window.order(mapToItem(null, -120, height + 4)) }
                Button { glyph: window.desk.choices.list ? "grid-view" : "view-list"; label: window.desk.choices.list ? qsTr("As covers") : qsTr("As a list"); onClicked: window.desk.choose("list", !window.desk.choices.list) }
                Button { glyph: "add"; label: qsTr("Add a game"); onClicked: own.begin() }
                Button { glyph: "settings"; label: qsTr("Preferences"); onClicked: preferences.open = true }
            }
        }
        FocusScope {
            id: stage
            property int currentIndex: 0
            property int count: 0
            function positionViewAtBeginning() {}
            anchors { fill: parent; topMargin: head.height + 8; rightMargin: !window.compact && window.chosen ? 16 + details.width : 0 }
            visible: !window.covered
            enabled: visible
            transform: Translate { id: slide }
            ParallelAnimation {
                id: turn
                NumberAnimation { target: stage; property: "opacity"; from: 0.2; to: 1; duration: Theme.calm; easing.type: Easing.OutCubic }
                NumberAnimation { target: slide; property: "y"; from: 10; to: 0; duration: Theme.calm; easing.type: Easing.OutCubic }
            }
            Loader { id: loader; anchors.fill: parent; focus: true; sourceComponent: window.desk.choices.list ? rows : cards; onLoaded: Qt.callLater(window.rest) }
            Component {
                id: cards
                GridView {
                    id: grid
                    readonly property int columns: Math.max(2, Math.floor(width / Theme.px(172)))
                    model: window.desk.shown
                    cellWidth: Math.floor(width / columns)
                    cellHeight: Math.round((cellWidth - 16) * 1.5) + 22 + Theme.px(34)
                    clip: true
                    reuseItems: true
                    cacheBuffer: 400
                    boundsBehavior: Flickable.StopAtBounds
                    keyNavigationEnabled: true
                    highlightMoveDuration: 120 * Theme.pace
                    activeFocusOnTab: true
                    bottomMargin: 8
                    header: Shelf { app: window; width: grid.width; onHeightChanged: if (grid.currentIndex < grid.columns) Qt.callLater(grid.positionViewAtBeginning) }
                    onCurrentIndexChanged: if (currentIndex < columns) Qt.callLater(positionViewAtBeginning) // with what is above them
                    delegate: GameCard { app: window; grid: GridView.view }
                    Keys.onReturnPressed: event => { if (event.modifiers) event.accepted = false; else if (count) window.reveal(window.desk.shown.key(currentIndex)); }
                    Keys.onEscapePressed: window.chosen ? window.chosen = "" : finder.text = ""
                    Keys.onPressed: event => window.type(event)
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Games")
                }
            }
            Component {
                id: rows
                ListView {
                    id: list
                    model: window.desk.shown
                    clip: true
                    reuseItems: true
                    boundsBehavior: Flickable.StopAtBounds
                    highlightMoveDuration: 0
                    activeFocusOnTab: true
                    delegate: GameRow { app: window; list: ListView.view }
                    Keys.onReturnPressed: event => { if (event.modifiers) event.accepted = false; else if (count) window.reveal(window.desk.shown.key(currentIndex)); }
                    Keys.onEscapePressed: window.chosen ? window.chosen = "" : finder.text = ""
                    Keys.onPressed: event => window.type(event)
                    Accessible.role: Accessible.List
                    Accessible.name: qsTr("Games")
                }
            }
            Thumb { visible: list && window.sight.count > 0 && share < 0.999; list: loader.item ?? nothing; parent: stage; x: stage.width - 1; Flickable { id: nothing; visible: false } }
            Column { // nothing to show
                visible: window.desk.shown.count === 0
                anchors.centerIn: parent
                width: Math.min(Theme.px(380), parent.width - 40)
                spacing: 10
                Glyph { anchors.horizontalCenter: parent.horizontalCenter; size: Theme.px(44); name: window.desk.words ? "search" : "sports-esports"; color: Theme.faint }
                Text { width: parent.width; horizontalAlignment: Text.AlignHCenter; wrapMode: Text.Wrap; textFormat: Text.PlainText; text: window.desk.reading ? qsTr("Looking for your games…") : window.desk.words ? qsTr("No game with these words") : window.desk.view === "favourites" ? qsTr("No favourites yet") : window.desk.view === "recent" ? qsTr("Nothing was played yet") : window.desk.view === "hidden" ? qsTr("Nothing is hidden") : qsTr("No games found"); color: Theme.text; font { pixelSize: Theme.px(15); weight: Font.DemiBold } }
                Words { visible: text !== ""; horizontalAlignment: Text.AlignHCenter; text: window.desk.reading || window.desk.words ? "" : window.desk.view === "all" ? qsTr("Waldrich Games looks in Steam, Heroic, Lutris, Bottles, Flatpak and the applications menu. A game that none of them knows can be added.") : "" }
                PillButton { visible: window.desk.view === "all" && !window.desk.words && !window.desk.reading; anchors.horizontalCenter: parent.horizontalCenter; glyph: "add"; text: qsTr("Add a game"); onClicked: own.begin() }
            }
        }
        Details {
            id: details
            app: window
            key: window.chosen
            readonly property bool on: window.chosen !== ""
            visible: opacity > 0
            enabled: on
            opacity: on ? 1 : 0
            Behavior on opacity { NumberAnimation { duration: Theme.quick } }
            width: window.compact ? parent.width : Theme.px(340)
            anchors { right: parent.right; top: parent.top; bottom: parent.bottom; topMargin: head.height + 8 }
            onClosed: { window.chosen = ""; window.rest(); }
        }
    }
    WindowButtons { x: 18; y: 1.5 + Theme.px(16); window: window }

    Toast { id: note; z: 60; lift: 18 }
    PreferencesSheet { id: preferences; app: window; z: 20 }
    OwnSheet { id: own; app: window; z: 20 }
    AskSheet { id: question; app: window }
    Picker { id: picker; onClosed: window.rest() }
    Loader {
        id: picture
        property string key
        active: false
        sourceComponent: FileDialog { title: qsTr("Choose a cover"); nameFilters: [qsTr("Pictures") + " (*.jpg *.jpeg *.png *.webp)"]; onAccepted: window.desk.setCover(picture.key, selectedFile) }
    }

    Repeater { // the edges resize the window
        model: window.filled ? [] : [Qt.TopEdge, Qt.BottomEdge, Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge | Qt.LeftEdge, Qt.TopEdge | Qt.RightEdge, Qt.BottomEdge | Qt.LeftEdge, Qt.BottomEdge | Qt.RightEdge]
        MouseArea {
            required property int modelData
            readonly property bool atLeft: modelData & Qt.LeftEdge
            readonly property bool atRight: modelData & Qt.RightEdge
            readonly property bool atTop: modelData & Qt.TopEdge
            readonly property bool atBottom: modelData & Qt.BottomEdge
            readonly property bool corner: (atLeft || atRight) && (atTop || atBottom)
            readonly property int thick: corner ? 10 : 5
            x: atRight ? window.width - thick : atLeft ? 0 : 10
            y: atBottom ? window.height - thick : atTop ? 0 : 10
            width: atLeft || atRight ? thick : window.width - 20
            height: atTop || atBottom ? thick : window.height - 20
            cursorShape: !corner ? (atLeft || atRight ? Qt.SizeHorCursor : Qt.SizeVerCursor) : atLeft === atTop ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: window.startSystemResize(modelData)
        }
    }
}
