// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QObject>
#include <QSet>
#include <QSocketNotifier>
#include <QStringList>
#include <QTimer>
#include <memory>

// Sees games begin and end, whoever started them, and does nothing in between. The kernel tells when a certain file is
// executed or written:
// - Steam runs each game under its program "reaper", and Lutris under "lutris-wrapper". They live as long as anything that the
//   game started lives, also when it forks, or when a launcher starts another one.
// - systemd puts each app of the menu and of Flatpak in a group of its own, that is empty when its last process has ended.
// - Heroic writes in its log when it starts one, and marks the processes of the game with its name.
class Spotter : public QObject
{
    Q_OBJECT

public:
    struct Places { // others only in a test
        QString proc = QStringLiteral("/proc");
        QByteArray only; // "NAME=value": just the processes with this in their environment
        QString groups; // where the groups of the apps are
        QStringList reapers, wrappers, logs; // files
        QList<int> after{150, 1500, 5000}; // ms from a hint to looking
        QList<int> later{1000, 3000, 8000, 20'000, 45'000, 90'000}; // and when a launcher may take its time
    };
    static Places usual();
    explicit Spotter(const Places &places, QObject *parent = nullptr);
    ~Spotter() override;
    void start();
    void expect(); // something was started from here: look a few times
    void forget(const QString &mark); // while began() is told of a group: it isn't a game
    int watches() const { return int(m_watched.size()); }

    // what: "steam:620", "lutris=Name of it", "heroic:gog:1207", "bottles:ID", "own:ID", or "app=org.kde.kpat"
    // mark: tells this run from another one
Q_SIGNALS:
    void began(const QString &what, const QString &mark, qint64 pid);
    void ended(const QString &what, const QString &mark);
    void looked(); // the first time

private:
    struct Run {
        QString what;
        int fd = -1; // of the process
        std::unique_ptr<QSocketNotifier> notifier;
        QString family; // the mark in the environment, when it isn't one process that lives as long as the game
        ~Run();
    };
    void arm();
    bool watch(const QString &path, uint mask);
    void hear();
    void later(const QList<int> &delays);
    void look();
    void groups();
    void group(const QString &name);
    void leave(const QString &mark);
    void take(const QString &what, const QString &mark, int pid, const QString &family = {});

    Places m_places;
    int m_fd = -1;
    std::unique_ptr<QSocketNotifier> m_notifier;
    QHash<QString, int> m_watched; // path: number
    QHash<int, QString> m_paths;
    QHash<QString, std::shared_ptr<Run>> m_runs; // by mark
    QSet<QString> m_known; // families that were told
    QHash<QString, QString> m_groups; // name of the group: what
    QList<qint64> m_due;
    QTimer m_timer, m_rearm;
    bool m_family = false; // the environments have to be read
};
