// SPDX-License-Identifier: GPL-3.0-or-later
pragma Singleton
import QtQuick

// Numbers in words, as they are written where the person lives.
QtObject {
    function number(value, digits) { return Number(value || 0).toLocaleString(Qt.locale(), "f", digits ?? 0); }
    function bytes(value) {
        const units = [qsTr("B"), "kB", "MB", "GB", "TB"];
        let i = 0, v = Math.max(0, value || 0);
        for (; v >= 999.5 && i < 4; ++i)
            v /= 1000;
        return number(v, i > 0 && v < 99.95 ? 1 : 0) + " " + units[i];
    }
    function time(seconds) {
        const m = Math.floor(seconds / 60), h = Math.floor(m / 60);
        if (h >= 100)
            return qsTr("%1 h").arg(number(h));
        return h ? qsTr("%1 h %2 min").arg(h).arg(m % 60) : qsTr("%1 min").arg(m);
    }
    function ago(seconds) { // days of the calendar, not of 24 hours
        if (!seconds)
            return qsTr("Never");
        const then = new Date(seconds * 1000), now = new Date();
        const days = Math.round((new Date(now.getFullYear(), now.getMonth(), now.getDate()) - new Date(then.getFullYear(), then.getMonth(), then.getDate())) / 86400000);
        if (days <= 0)
            return qsTr("Today");
        if (days === 1)
            return qsTr("Yesterday");
        return days < 14 ? qsTr("%n day(s) ago", "", days) : then.toLocaleDateString(Qt.locale(), Locale.ShortFormat);
    }
    function source(id) {
        return ({ steam: "Steam", epic: "Epic Games", gog: "GOG", amazon: "Amazon Games", heroic: "Heroic", lutris: "Lutris", bottles: "Bottles", flatpak: "Flatpak", desktop: qsTr("Applications menu"), own: qsTr("Added by you") })[id] ?? id;
    }
    function launcher(id) { return ({ epic: "Heroic", gog: "Heroic", amazon: "Heroic" })[id] ?? source(id); }
}
