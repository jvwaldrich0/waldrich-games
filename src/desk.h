// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "art.h"
#include "library.h"
#include "shown.h"
#include "times.h"

#include <QFileSystemWatcher>
#include <QFutureWatcher>
#include <QObject>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration/qqmlintegration.h>
#include <atomic>

// All that the window shows and does. What runs is known by the service, see keeper.h.
class Desk : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("one for the window")
    Q_PROPERTY(Shown *shown READ shown CONSTANT)
    Q_PROPERTY(QString view READ view WRITE setView NOTIFY changed) // "all", "recent", "favourites", "hidden", or a source
    Q_PROPERTY(QString words READ words WRITE setWords NOTIFY changed)
    Q_PROPERTY(QVariantMap choices READ choices NOTIFY chosen) // order, list, covers, away, pad
    Q_PROPERTY(QVariantList sources READ sources NOTIFY read) // [{ id, count }]
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY read) // all, recent, favourites, hidden, bare
    Q_PROPERTY(QVariantList recent READ recent NOTIFY read) // keys
    Q_PROPERTY(QVariantMap now READ now NOTIFY nowChanged) // see Keeper::State()
    Q_PROPERTY(bool playing READ playing NOTIFY nowChanged)
    Q_PROPERTY(bool reading READ reading NOTIFY read) // for the first time
    Q_PROPERTY(bool awake MEMBER m_awake WRITE setAwake NOTIFY changed) // the window is seen; else nothing is read
    Q_PROPERTY(int stamp READ stamp NOTIFY read) // grows with each change

public:
    explicit Desk(QObject *parent = nullptr);
    ~Desk() override;
    Shown *shown() const { return m_shown; }
    Art *art() { return &m_art; }
    QString view() const { return m_view; }
    void setView(const QString &view);
    QString words() const { return m_words; }
    void setWords(const QString &words);
    QVariantMap choices() const;
    QVariantList sources() const { return m_sources; }
    QVariantMap counts() const { return m_counts; }
    QVariantList recent() const { return m_recent; }
    QVariantMap now() const { return m_now; }
    bool playing() const { return !m_now.value(QStringLiteral("running")).toList().isEmpty(); }
    bool reading() const { return m_reading; }
    void setAwake(bool awake);
    int stamp() const { return m_stamp; }
    Game game(const QString &key) const { return m_games.value(m_places.value(key, -1)); }
    QString chosenCover(const QString &key) const;

    Q_INVOKABLE QVariantMap item(const QString &key) const; // for a card
    Q_INVOKABLE QVariantMap about(const QString &key) const; // all of it
    Q_INVOKABLE void play(const QString &key);
    Q_INVOKABLE void ask(const QString &key, const QString &what); // its launcher: "uninstall", "properties", "launcher"
    Q_INVOKABLE void choose(const QString &name, const QVariant &value);
    Q_INVOKABLE void favourite(const QString &key, bool on);
    Q_INVOKABLE void hide(const QString &key, bool on);
    Q_INVOKABLE void measure(const QString &key); // answers with measured()
    Q_INVOKABLE void open(const QString &folder);
    Q_INVOKABLE void copy(const QString &text);
    Q_INVOKABLE QString put(const QVariantMap &own); // a game of one's own: id (or none), name, program, arguments, folder; what is wrong, or nothing
    Q_INVOKABLE void drop(const QString &key); // only the entry here
    Q_INVOKABLE void setCover(const QString &key, const QUrl &file); // or none
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QString local(const QUrl &url) const { return url.toLocalFile(); }
    Q_INVOKABLE double clock() const { return double(Times::clock()); }

Q_SIGNALS:
    void changed();
    void chosen();
    void read();
    void nowChanged();
    void said(const QString &word); // something is in the way
    void measured(const QString &key, const QVariantMap &sizes); // folder, prefix, shaders
    void began(); // a game
    void ended();

private Q_SLOTS:
    void look(); // what the service knows

private:
    void take(const Library::Found &found);
    void sort();
    void call(const QString &method, const QVariantList &words, bool says);
    void front(const QString &method, const QVariantList &words); // with the right to come to the front
    bool change(const std::function<void(Shelf &)> &how);

    Shown *m_shown;
    Art m_art;
    QString m_view = QStringLiteral("all"), m_words;
    Shelf m_shelf;
    Times m_times;
    QList<Game> m_games;
    QHash<QString, int> m_places;
    QVariantList m_sources, m_recent;
    QVariantMap m_counts, m_now;
    bool m_reading = true, m_awake = true, m_dirty = false;
    int m_stamp = 0;
    QFutureWatcher<Library::Found> m_reader;
    QFileSystemWatcher m_watcher;
    QTimer m_soon;
    std::shared_ptr<std::atomic<bool>> m_measuring;
};
