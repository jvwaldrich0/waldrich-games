// SPDX-License-Identifier: GPL-3.0-or-later
#include "desk.h"
#include "entry.h"
#include "files.h"
#include "text.h"

#include <KWaylandExtras>
#include <KWindowSystem>
#include <QClipboard>
#include <QCollator>
#include <QCryptographicHash>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QStandardPaths>
#include <QtConcurrent>
#include <algorithm>
#include <fts.h>
#include <malloc.h>

using namespace Qt::StringLiterals;

namespace
{
QString plain(const QString &text) // for searching: small letters without their marks
{
    QString out;
    for (const QChar c : text.normalized(QString::NormalizationForm_KD))
        if (c.category() != QChar::Mark_NonSpacing)
            out += c.toCaseFolded();
    return out;
}

qint64 weigh(const QString &folder, const std::atomic<bool> &stop) // what it takes on the disk, without following links
{
    if (folder.isEmpty() || !Files::folder(folder))
        return -1;
    QByteArray path = QFile::encodeName(folder);
    char *const all[] = {path.data(), nullptr};
    FTS *tree = fts_open(all, FTS_PHYSICAL | FTS_XDEV | FTS_NOCHDIR, nullptr);
    if (!tree)
        return -1;
    qint64 sum = 0;
    while (const FTSENT *one = fts_read(tree)) {
        if (stop)
            break;
        if (one->fts_info != FTS_DP && one->fts_info != FTS_NS && one->fts_info != FTS_ERR && one->fts_info != FTS_DNR)
            sum += qint64(one->fts_statp->st_blocks) * 512;
    }
    fts_close(tree);
    return sum;
}

const QString Service = QStringLiteral(APP_ID), Path = u"/Games"_s;
}

Desk::Desk(QObject *parent)
    : QObject(parent)
    , m_shown(new Shown([this](const QString &key) { return item(key); }, this))
    , m_shelf(Shelf::read())
    , m_times(Times::read())
{
    m_art.setNetwork(choices()[u"covers"_s].toBool());
    m_soon.setSingleShot(true);
    m_soon.setInterval(1500);
    connect(&m_soon, &QTimer::timeout, this, &Desk::refresh);
    const auto dirty = [this] {
        m_dirty = true;
        if (m_awake && !m_soon.isActive())
            m_soon.start();
    };
    connect(&m_watcher, &QFileSystemWatcher::fileChanged, this, dirty);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, this, dirty);
    connect(&m_reader, &QFutureWatcherBase::finished, this, [this] { take(m_reader.result()); });

    auto bus = QDBusConnection::sessionBus();
    bus.connect(Service, Path, Service, u"Changed"_s, this, SLOT(look()));
    auto *watcher = new QDBusServiceWatcher(Service, bus, QDBusServiceWatcher::WatchForOwnerChange, this);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &, const QString &, const QString &now) {
        if (!now.isEmpty())
            look();
    });
    look();
    if (m_shelf.broken)
        QMetaObject::invokeMethod(this, [this] { Q_EMIT said(u"shelf"_s); }, Qt::QueuedConnection);

    // the games of the last time at once, and then what is there now
    if (const auto before = Library::remembered(); !before.isEmpty())
        take({before, {}});
    refresh();
}

Desk::~Desk()
{
    if (m_measuring)
        *m_measuring = true;
    m_reader.waitForFinished();
}

QVariantMap Desk::choices() const
{
    QVariantMap out{{u"order"_s, u"last"_s}, {u"list"_s, false}, {u"covers"_s, false}, {u"away"_s, u"minimize"_s}, {u"pad"_s, true}};
    out.insert(m_shelf.choices.toVariantMap());
    return out;
}

void Desk::setAwake(bool awake)
{
    if (awake == m_awake)
        return;
    m_awake = awake;
    if (!awake) {
        m_soon.stop();
        malloc_trim(0);
    } else if (m_dirty) {
        refresh();
    }
    Q_EMIT changed();
}

void Desk::refresh()
{
    if (m_reader.isRunning()) {
        m_dirty = true;
        return;
    }
    m_dirty = false;
    m_reader.setFuture(QtConcurrent::run([shelf = m_shelf] { return Library::read(shelf, Library::remembered()); }));
}

void Desk::take(const Library::Found &found)
{
    m_games = found.games;
    m_places.clear();
    for (int i = 0; i < m_games.size(); ++i)
        m_places[m_games[i].key] = i;
    if (!found.watch.isEmpty()) {
        m_reading = false;
        if (const QStringList old = m_watcher.files() + m_watcher.directories(); !old.isEmpty())
            m_watcher.removePaths(old);
        QStringList paths = found.watch;
        paths.removeIf([](const QString &path) { return !QFile::exists(path); });
        if (!paths.isEmpty())
            m_watcher.addPaths(paths);
        (void)QtConcurrent::run([games = m_games] { Library::remember(games); });
    } else if (!m_reader.isRunning() && m_reader.future().isFinished() && m_reader.future().resultCount()) {
        m_reading = false; // there is no launcher at all
    }
    sort();
    if (m_dirty && m_awake)
        m_soon.start();
}

QString Desk::chosenCover(const QString &key) const
{
    const QString name = m_shelf.marks.value(key).cover;
    return name.isEmpty() ? QString() : Shelf::folder() + u"/covers/"_s + name;
}

static qint64 lastOf(const Game &game, const Times &times) { return qMax(game.last, times.totals.value(game.key).last); }

void Desk::sort()
{
    struct Line {
        QString key, name;
        QCollatorSortKey sort;
        qint64 last, value;
        bool favourite;
    };
    QCollator collator;
    collator.setNumericMode(true);
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    const QString order = choices()[u"order"_s].toString();
    const QStringList wanted = plain(m_words).split(u' ', Qt::SkipEmptyParts);
    QList<Line> lines;
    QHash<QString, int> sources;
    QList<std::pair<qint64, QString>> recent;
    int hidden = 0, favourites = 0, bare = 0;
    for (const Game &game : std::as_const(m_games)) {
        const Shelf::Mark mark = m_shelf.marks.value(game.key);
        const qint64 last = lastOf(game, m_times);
        if (mark.hidden) {
            ++hidden;
        } else {
            ++sources[game.source];
            favourites += mark.favourite;
            if (last)
                recent << std::pair(last, game.key);
        }
        if (mark.hidden != (m_view == u"hidden"))
            continue;
        if ((m_view == u"favourites" && !mark.favourite) || (m_view == u"recent" && !last) || (!QStringList{u"all"_s, u"favourites"_s, u"recent"_s, u"hidden"_s}.contains(m_view) && game.source != m_view))
            continue;
        if (!wanted.isEmpty()) {
            const QString name = plain(game.name);
            if (!std::ranges::all_of(wanted, [&](const QString &word) { return name.contains(word); }))
                continue;
        }
        const Times::Total total = m_times.totals.value(game.key);
        const qint64 value = order == u"time" ? (game.played >= 0 ? game.played : total.seconds) : order == u"size" ? game.size : last;
        lines.append(Line{game.key, game.name, collator.sortKey(game.name), last, value, mark.favourite});
    }
    const bool byName = order == u"name" && m_view != u"recent";
    std::ranges::stable_sort(lines, [&](const Line &a, const Line &b) {
        const qint64 x = m_view == u"recent" ? a.last : a.value, y = m_view == u"recent" ? b.last : b.value;
        return !byName && x != y ? x > y : a.sort < b.sort;
    });
    std::ranges::sort(recent, std::greater());
    m_recent.clear();
    for (const auto &[last, key] : recent.first(qMin<qsizetype>(6, recent.size())))
        m_recent << key;
    m_sources.clear();
    for (const char *id : {"steam", "epic", "gog", "amazon", "heroic", "lutris", "bottles", "flatpak", "desktop", "own"})
        if (const int count = sources.value(QString::fromLatin1(id)))
            m_sources << QVariantMap{{u"id"_s, QString::fromLatin1(id)}, {u"count"_s, count}};
    m_counts = {{u"all"_s, int(m_games.size()) - hidden}, {u"recent"_s, int(recent.size())}, {u"favourites"_s, favourites}, {u"hidden"_s, hidden}, {u"bare"_s, bare}};
    QStringList keys;
    keys.reserve(lines.size());
    for (const Line &line : std::as_const(lines))
        keys << line.key;
    ++m_stamp;
    m_shown->set(keys);
    Q_EMIT read();
}

void Desk::setView(const QString &view)
{
    if (view == m_view)
        return;
    m_view = view;
    sort();
    Q_EMIT changed();
}

void Desk::setWords(const QString &words)
{
    if (words == m_words)
        return;
    m_words = words;
    sort();
    Q_EMIT changed();
}

QVariantMap Desk::item(const QString &key) const
{
    const Game one = game(key);
    const Shelf::Mark mark = m_shelf.marks.value(key);
    const Times::Total total = m_times.totals.value(key);
    const auto among = [&](const QString &list) {
        const QVariantList all = m_now.value(list).toList();
        return std::ranges::any_of(all, [&](const QVariant &item) { return item.toMap().value(u"key"_s) == key; });
    };
    return {{u"key"_s, one.key}, {u"name"_s, one.name}, {u"source"_s, one.source}, {u"last"_s, lastOf(one, m_times)}, {u"played"_s, one.played >= 0 ? one.played : total.seconds}, {u"size"_s, one.size}, {u"there"_s, one.there}, {u"ready"_s, one.ready},
        {u"favourite"_s, mark.favourite}, {u"hidden"_s, mark.hidden}, {u"cover"_s, int(qHash(mark.cover) & 0xffffff)}, {u"running"_s, among(u"running"_s)}, {u"starting"_s, among(u"starting"_s)}};
}

QVariantMap Desk::about(const QString &key) const
{
    const Game one = game(key);
    if (one.key.isEmpty())
        return {};
    QVariantMap out = item(key);
    const Times::Total total = m_times.totals.value(key);
    out.insert({{u"counted"_s, one.played}, {u"own"_s, total.seconds}, {u"sessions"_s, total.sessions}, {u"folder"_s, one.folder}, {u"prefix"_s, one.prefix}, {u"shared"_s, one.shared}, {u"proton"_s, one.proton}, {u"options"_s, one.options},
        {u"shortcut"_s, one.shortcut}, {u"chosen"_s, !m_shelf.marks.value(key).cover.isEmpty()}, {u"startable"_s, one.there && !one.command.isEmpty() && !Entry::program(one.command[0]).isEmpty()}});
    for (const char *what : {"uninstall", "properties", "launcher"})
        out[u"can-"_s + QLatin1StringView(what)] = !Library::command(one, QString::fromLatin1(what)).isEmpty();
    for (const Shelf::Own &own : m_shelf.own)
        if (u"own:"_s + own.id == key)
            out.insert({{u"id"_s, own.id}, {u"program"_s, own.program}, {u"arguments"_s, own.arguments}, {u"start"_s, own.folder}});
    return out;
}

// ---- the service

void Desk::look()
{
    auto *wait = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(Service, Path, Service, u"State"_s), 5000), this);
    connect(wait, &QDBusPendingCallWatcher::finished, this, [this, wait] {
        wait->deleteLater();
        const QDBusPendingReply<QString> answer = *wait;
        const QVariantMap now = answer.isError() ? QVariantMap() : QJsonDocument::fromJson(answer.value().toUtf8()).object().toVariantMap();
        if (now == m_now)
            return;
        const bool before = playing();
        m_now = now;
        const Times times = Times::read();
        const bool counted = times.totals.size() != m_times.totals.size() || std::ranges::any_of(times.totals.keys(), [&](const QString &key) { return times.totals[key].sessions != m_times.totals.value(key).sessions; });
        m_times = times;
        if (counted) {
            m_dirty = true; // its launcher has counted too
            sort();
        } else if (m_shown->count()) {
            Q_EMIT m_shown->dataChanged(m_shown->index(0), m_shown->index(m_shown->count() - 1));
        }
        Q_EMIT nowChanged();
        if (playing() && !before)
            Q_EMIT began();
        else if (!playing() && before)
            Q_EMIT ended();
        if (m_dirty && m_awake)
            m_soon.start();
    });
}

void Desk::call(const QString &method, const QVariantList &words, bool says)
{
    auto message = QDBusMessage::createMethodCall(Service, Path, Service, method);
    message.setArguments(words);
    auto *wait = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 15'000), this);
    connect(wait, &QDBusPendingCallWatcher::finished, this, [this, wait, says] {
        wait->deleteLater();
        if (wait->isError())
            Q_EMIT said(u"service"_s);
        else if (const QString word = wait->reply().arguments().value(0).toString(); says && !word.isEmpty())
            Q_EMIT said(word);
    });
}

void Desk::front(const QString &method, const QVariantList &words)
{
    QWindow *window = QGuiApplication::focusWindow();
    if (!window || !KWindowSystem::isPlatformWayland()) {
        call(method, words + QVariantList{QString()}, true);
        return;
    }
    KWaylandExtras::xdgActivationToken(window, QStringLiteral(APP_ID)).then(this, [this, method, words](const QString &token) { call(method, words + QVariantList{token}, true); });
}

void Desk::play(const QString &key) { front(u"Start"_s, {key}); }
void Desk::ask(const QString &key, const QString &what) { front(u"Ask"_s, {key, what}); }

// ---- the shelf

bool Desk::change(const std::function<void(Shelf &)> &how)
{
    if (!Shelf::change(how)) {
        Q_EMIT said(u"shelf"_s);
        return false;
    }
    m_shelf = Shelf::read();
    return true;
}

void Desk::choose(const QString &name, const QVariant &value)
{
    if (QStringList{u"hold"_s, u"awake"_s, u"boost"_s, u"overlay"_s}.contains(name)) { // these belong to the service
        call(u"Choose"_s, {name, value.toBool()}, false);
        return;
    }
    change([&](Shelf &shelf) { shelf.choices[name] = QJsonValue::fromVariant(value); });
    if (name == u"covers")
        m_art.setNetwork(value.toBool());
    if (name == u"order")
        sort();
    Q_EMIT chosen();
}

void Desk::favourite(const QString &key, bool on)
{
    if (m_places.contains(key) && change([&](Shelf &shelf) { shelf.marks[key].favourite = on; }))
        sort();
}

void Desk::hide(const QString &key, bool on)
{
    if (m_places.contains(key) && change([&](Shelf &shelf) { shelf.marks[key].hidden = on; }))
        sort();
}

QString Desk::put(const QVariantMap &own)
{
    Shelf::Own game{own[u"id"_s].toString(), Text::name(own[u"name"_s].toString().trimmed().toUtf8()), own[u"program"_s].toString().trimmed(), own[u"arguments"_s].toString().trimmed(), own[u"folder"_s].toString().trimmed()};
    if (game.name.isEmpty())
        return u"name"_s;
    const QFileInfo program(game.program);
    if (!game.program.startsWith(u'/') || !program.isFile() || (!program.isExecutable() && !game.program.endsWith(u".exe"_s, Qt::CaseInsensitive)))
        return u"program"_s;
    if (game.program.endsWith(u".exe"_s, Qt::CaseInsensitive) && Entry::program(u"wine"_s).isEmpty())
        return u"wine"_s;
    bool good = false;
    Entry::words(game.arguments, &good);
    if (!good)
        return u"arguments"_s;
    if (!game.folder.isEmpty() && !(game.folder.startsWith(u'/') && Files::folder(game.folder)))
        return u"folder"_s;
    if (game.id.isEmpty())
        game.id = QString::number(QRandomGenerator::system()->generate(), 16);
    if (!change([&](Shelf &shelf) {
            shelf.own.removeIf([&](const Shelf::Own &one) { return one.id == game.id; });
            shelf.own << game;
        }))
        return u"shelf"_s;
    refresh();
    return {};
}

void Desk::drop(const QString &key)
{
    if (!key.startsWith(u"own:"_s))
        return;
    setCover(key, {});
    if (change([&](Shelf &shelf) {
            shelf.own.removeIf([&](const Shelf::Own &one) { return u"own:"_s + one.id == key; });
            shelf.marks.remove(key);
        }))
        refresh();
}

void Desk::setCover(const QString &key, const QUrl &file)
{
    const QString old = chosenCover(key);
    QString name;
    if (!file.isEmpty()) { // made again from its points, in a size that is enough, so nothing else of the file is kept
        const QImage image = m_art.picture(file.toLocalFile(), QSize(600, 900));
        name = QString::fromLatin1(QCryptographicHash::hash((key + QString::number(QRandomGenerator::system()->generate64())).toUtf8(), QCryptographicHash::Sha1).toHex()) + u".png"_s;
        if (image.isNull()) {
            Q_EMIT said(u"picture"_s);
            return;
        }
        QDir().mkpath(Shelf::folder() + u"/covers"_s);
        if (!image.save(Shelf::folder() + u"/covers/"_s + name)) {
            Q_EMIT said(u"shelf"_s);
            return;
        }
    }
    if (!change([&](Shelf &shelf) { shelf.marks[key].cover = name; }))
        return;
    if (!old.isEmpty())
        QFile::remove(old); // one of ours
    sort();
}

void Desk::measure(const QString &key)
{
    if (m_measuring)
        *m_measuring = true;
    m_measuring = std::make_shared<std::atomic<bool>>(false);
    const Game one = game(key);
    auto *watcher = new QFutureWatcher<QVariantMap>(this);
    connect(watcher, &QFutureWatcherBase::finished, this, [this, watcher, key] {
        watcher->deleteLater();
        if (const QVariantMap sizes = watcher->result(); !sizes.isEmpty())
            Q_EMIT measured(key, sizes);
    });
    watcher->setFuture(QtConcurrent::run([one, stop = m_measuring]() -> QVariantMap {
        const bool installed = one.source != u"own" && one.source != u"desktop"; // else the folder may be the whole home
        const QVariantMap out{{u"folder"_s, one.size >= 0 ? one.size : installed ? weigh(one.folder, *stop) : -1}, {u"prefix"_s, weigh(one.prefix, *stop)}, {u"shaders"_s, weigh(one.shaders, *stop)}};
        return *stop ? QVariantMap() : out;
    }));
}

void Desk::open(const QString &folder)
{
    if (Files::folder(folder)) // a file could be a program
        QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    else
        Q_EMIT said(u"folder"_s);
}

void Desk::copy(const QString &text) { QGuiApplication::clipboard()->setText(text); }
