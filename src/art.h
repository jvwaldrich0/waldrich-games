// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "decoder.h"
#include "library.h"

#include <QHash>
#include <QImage>
#include <QMutex>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QThread>
#include <QUrl>
#include <QWaitCondition>
#include <functional>

// Finds the cover of a game: the one that was chosen, those that its launcher keeps on the disk, and, only when that is allowed,
// the one of its shop. Looking and decoding happen in a thread of their own; what was asked for last comes first.
class Art : public QObject
{
    Q_OBJECT

public:
    using Done = std::function<void(const QImage &)>;
    explicit Art(QObject *parent = nullptr);
    ~Art() override;
    quint64 ask(const Game &game, const QString &chosen, const QSize &size, Done done);
    void cancel(quint64 id);
    void setNetwork(bool allowed) { m_network = allowed; }
    QImage picture(const QString &path, const QSize &size); // now; it waits for the others

    static QStringList files(const Game &game); // where its launcher may have it
    static QUrl address(const Game &game); // in its shop, or nothing
    static bool allowed(const QUrl &url);
    static QString kept(const QUrl &url); // the file that it is kept in

    // others only in a test
    static inline QString shop = QStringLiteral("https://shared.steamstatic.com/store_item_assets/steam/apps/%1/library_600x900.jpg");
    static inline qint64 most = 8 << 20;

private:
    struct Job {
        quint64 id;
        Game game;
        QString chosen;
        QSize size;
        Done done;
        bool fetched = false;
    };
    void work();
    void finish(const Job &job, const QImage &image);
    void fetch(const Job &job);
    void next();

    QThread *m_thread;
    QMutex m_mutex, m_busy;
    QWaitCondition m_wake;
    QList<Job> m_jobs;
    QSet<quint64> m_wanted;
    bool m_end = false, m_network = false;
    quint64 m_last = 0;
    Decoder m_decoder;
    QNetworkAccessManager *m_net = nullptr;
    QHash<QUrl, QList<Job>> m_waiting; // for the shop
    QList<QUrl> m_urls;
    int m_loading = 0;
};
