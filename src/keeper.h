// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "hush.h"
#include "library.h"
#include "spotter.h"
#include "times.h"

#include <QHash>
#include <QObject>
#include <QTimer>

// Knows what runs, counts its time and keeps the quiet around it. The window and the island ask it over D-Bus.
class Keeper : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "lu.waldrich.Games")

public:
    explicit Keeper(const Spotter::Places &places, QObject *parent = nullptr);
    bool claim(); // the name on the bus: there is one of it
    void start();
    struct Played {
        QString key, name;
        qint64 last = 0; // seconds since 1970, 0 when it isn't known
    };
    QList<Played> games() const; // without the hidden ones, the one played last first
    int grace = 2000; // ms between the end of one process of a game and the beginning of the next

public Q_SLOTS:
    Q_SCRIPTABLE QString State(); // in JSON
    // They answer with nothing, or with what is in the way: "unknown", "away" (its disk), "launcher", "running" or "failed"
    Q_SCRIPTABLE QString Start(const QString &key, const QString &token);
    Q_SCRIPTABLE QString Ask(const QString &key, const QString &what, const QString &token); // "uninstall", "properties", "launcher"
    Q_SCRIPTABLE bool Choose(const QString &name, bool on); // "hold", "awake", "boost", "overlay"

Q_SIGNALS:
    Q_SCRIPTABLE void Changed();

private:
    struct Known {
        QString name;
        qint64 last = 0;
        bool hidden = false;
    };
    struct Playing {
        Times::Session session;
        QHash<QString, qint64> pids; // by mark
        qint64 ended = 0, wall = 0; // when the last of them did
    };
    void refresh();
    QString keyOf(const QString &what); // of the game, or nothing
    void began(const QString &what, const QString &mark, qint64 pid);
    void ended(const QString &mark);
    void close();
    void settle(); // the quiet, the notes on the disk, and tells
    void write();
    QString ask(const QString &key, const QString &what, const QString &token);

    Times m_times;
    Hush m_hush;
    Spotter m_spotter;
    QHash<QString, Known> m_games;
    QHash<QString, Playing> m_playing; // by key
    QHash<QString, qint64> m_starting; // key: since when
    QTimer m_beat, m_close, m_started;
};
