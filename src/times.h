// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QString>

// How long each game ran, counted here. Written only by the service, read by the window too.
// The clock is the one that stands still while the computer sleeps and that nobody can set. A game that is running is noted
// at its start and every few minutes, so when everything ends at once, only the time since the last note is lost.
class Times
{
public:
    struct Total {
        QString name;
        qint64 seconds = 0, last = 0; // last: seconds since 1970
        int sessions = 0;
    };
    struct Session {
        QString key, name;
        QStringList marks; // of what was seen running: "pid:start" or the name of a group
        qint64 from = 0, beat = 0; // milliseconds of that clock
        qint64 since = 0, seen = 0; // seconds since 1970: at its start, and at the last note
    };
    QHash<QString, Total> totals;
    QList<Session> now; // what was running when it was written
    QString boot; // the clock starts anew with the computer
    bool hold = false; // notices, while a game runs
    bool awake = true; // the screen, when the game doesn't see to it
    bool boost = true; // GameMode, when it is installed
    bool overlay = false; // MangoHud, for what is started without a launcher
    bool broken = false;

    static QString path();
    static Times read();
    bool write() const;
    void end(const Session &session, qint64 at, qint64 wall); // at: when it ended, by that clock

    static qint64 clock();
    static QString thisBoot();
};
