// SPDX-License-Identifier: GPL-3.0-or-later
#include "library.h"
#include "entry.h"
#include "files.h"
#include "text.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUrlQuery>
#include <algorithm>
#include <functional>
#include <sqlite3.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
constexpr int MostGames = 50'000;

QString data() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation); }
QString config() { return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation); }

QJsonObject json(const QString &path)
{
    return QJsonDocument::fromJson(Files::read(path, 32 << 20)).object();
}
QString text(const QByteArray &bytes) { return Text::name(bytes.trimmed()); }
QString text(const QJsonValue &value) { return Text::name(value.toString().trimmed().toUtf8()); }
QString place(const QString &path) { return path.startsWith(u'/') && !path.contains(QChar(0)) && path.size() < 4096 ? QDir::cleanPath(path) : QString(); }
qint64 count(const QByteArray &value) { return qMax(0LL, value.toLongLong()); }

QStringList flatpak(const QString &app, const QString &command = {})
{
    for (const QString &root : {data() + u"/flatpak"_s, u"/var/lib/flatpak"_s})
        if (Files::folder(root + u"/app/"_s + app)) {
            QStringList out{u"flatpak"_s, u"run"_s};
            if (!command.isEmpty())
                out << u"--command="_s + command;
            return out << app;
        }
    return {};
}
QStringList native(const QString &program) { return Entry::program(program).isEmpty() ? QStringList() : QStringList{program}; }

// ---- Steam

struct Played {
    qint64 last = 0, minutes = 0;
    QString options;
};

// The account that was used last. Its number is the name of a folder, so no file with names or tokens has to be opened.
QString person(const QString &home)
{
    QString best;
    QDateTime when;
    const auto people = QDir(home + u"/userdata"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString &one : people) {
        const QFileInfo file(home + u"/userdata/"_s + one + u"/config/localconfig.vdf"_s);
        if (Library::isNumber(one) && one != u"0" && file.exists() && (best.isEmpty() || file.lastModified() > when)) {
            best = home + u"/userdata/"_s + one + u"/config"_s;
            when = file.lastModified();
        }
    }
    return best;
}

QHash<QByteArray, Played> times(const QString &person)
{
    QHash<QByteArray, Played> out;
    if (person.isEmpty())
        return out;
    // UserLocalConfigStore/Software/Valve/Steam/apps/620/Playtime
    Files::vdf(Files::read(person + u"/localconfig.vdf"_s), [&](const Files::Path &path, const QByteArray &value) {
        if (path.size() != 7 || path[4] != "apps" || path[3] != "steam" || out.size() > MostGames)
            return;
        if (path[6] == "lastplayed")
            out[path[5]].last = count(value);
        else if (path[6] == "playtime")
            out[path[5]].minutes = count(value);
        else if (path[6] == "launchoptions")
            out[path[5]].options = Text::name(value, 2000);
    });
    return out;
}

QString protonOf(const QString &prefix) // the one that made it; the choice itself is in a file with tokens, which isn't opened
{
    return prefix.isEmpty() ? QString() : Text::name(Files::read(prefix + u"/version"_s, 4096).split('\n').value(0).trimmed(), 60);
}

void readSteam(const Library::Launcher &launcher, const QHash<QString, Game> &before, Library::Found &out)
{
    const QString home = launcher.home;
    if (!Files::folder(home))
        return;
    const QString own = person(home);
    const auto played = times(own);
    out.watch << home + u"/steamapps/libraryfolders.vdf"_s << home + u"/steamapps"_s;
    if (!own.isEmpty())
        out.watch << own + u"/localconfig.vdf"_s << own + u"/shortcuts.vdf"_s << own;
    const auto make = [&](const QString &id) {
        Game game;
        game.key = u"steam:"_s + id;
        game.source = u"steam"_s;
        game.home = home;
        const Played times = played.value(id.toLatin1());
        game.last = times.last;
        game.played = times.minutes * 60;
        game.options = times.options;
        if (!launcher.command.isEmpty())
            game.command = launcher.command + QStringList{u"steam://rungameid/"_s + id};
        return game;
    };

    QHash<QByteArray, QHash<QByteArray, qint64>> listed; // library, app: size
    QByteArray library;
    Files::vdf(Files::read(home + u"/steamapps/libraryfolders.vdf"_s), [&](const Files::Path &path, const QByteArray &value) {
        if (path.size() == 3 && path[2] == "path")
            library = value;
        else if (path.size() == 4 && path[2] == "apps" && listed.size() < 100 && listed[library].size() < MostGames)
            listed[library].insert(path[3], count(value));
    });
    static const QRegularExpression name(u"^appmanifest_([0-9]{1,10})\\.acf$"_s);
    for (const QByteArray &bytes : Library::steamFolders(home)) {
        const QString folder = place(QFile::decodeName(bytes)), apps = folder + u"/steamapps"_s;
        if (folder.isEmpty())
            continue;
        if (!Files::folder(apps)) { // its disk isn't there: what was in it is known by number only
            QString above = folder;
            while (!Files::folder(above))
                above = QFileInfo(above).path();
            out.watch << above;
            const auto there = listed.value(bytes);
            for (auto it = there.cbegin(); it != there.cend(); ++it) {
                const QString id = QString::fromLatin1(it.key());
                const Game old = before.value(u"steam:"_s + id);
                if (!Library::isNumber(id) || old.name.isEmpty()) // a runtime, or something that was never seen
                    continue;
                Game game = make(id);
                game.name = old.name;
                game.folder = old.folder;
                game.size = it.value();
                game.there = false;
                out.games << game;
            }
            continue;
        }
        out.watch << apps;
        QDirIterator files(apps, {u"appmanifest_*.acf"_s}, QDir::Files);
        while (files.hasNext() && out.games.size() < MostGames) {
            files.next();
            const auto match = name.match(files.fileName());
            if (!match.hasMatch())
                continue;
            const QString id = match.captured(1);
            QByteArray title, install, app;
            qint64 size = -1;
            uint state = 0;
            // a file that is being written ends too early: what was read until there is used when it has a name
            Files::vdf(Files::read(files.filePath(), 4 << 20), [&](const Files::Path &path, const QByteArray &value) {
                if (path.size() != 2)
                    return;
                if (path[1] == "name")
                    title = value;
                else if (path[1] == "installdir")
                    install = value;
                else if (path[1] == "appid")
                    app = value;
                else if (path[1] == "sizeondisk")
                    size = count(value);
                else if (path[1] == "stateflags")
                    state = value.toUInt();
            });
            if (title.isEmpty() || app != id.toLatin1() || id == u"228980") // the last one: what games share
                continue;
            Game game = make(id);
            game.name = text(title);
            const QString inside = QFile::decodeName(install);
            if (!inside.isEmpty() && !inside.contains(u'/') && inside != u".." && inside != u"." && !inside.contains(QChar(0)))
                game.folder = apps + u"/common/"_s + inside;
            if (!game.folder.isEmpty() && QFile::exists(game.folder + u"/toolmanifest.vdf"_s)) // Proton and the runtimes
                continue;
            game.size = size;
            game.ready = state & 4;
            if (const QString prefix = apps + u"/compatdata/"_s + id; Files::folder(prefix)) {
                game.prefix = prefix;
                game.proton = protonOf(prefix);
            }
            if (const QString shaders = apps + u"/shadercache/"_s + id; Files::folder(shaders))
                game.shaders = shaders;
            out.games << game;
        }
    }

    if (own.isEmpty())
        return;
    QHash<QByteArray, QHash<QByteArray, QByteArray>> shortcuts;
    Files::binaryVdf(Files::read(own + u"/shortcuts.vdf"_s, 16 << 20), [&](const Files::Path &path, const QByteArray &value) {
        if (path.size() == 3 && path[0] == "shortcuts" && shortcuts.size() < 5000)
            shortcuts[path[1]].insert(path[2], value);
    });
    for (const auto &one : std::as_const(shortcuts)) {
        const quint32 app = quint32(one["appid"].toLongLong());
        if (!app || one["appname"].isEmpty())
            continue;
        // what it opens may be in another launcher that is read too
        const QStringList target = Entry::words(QString::fromUtf8(one["exe"])) + Entry::words(QString::fromUtf8(one["launchoptions"]));
        Game game = make(QString::number(quint64(app) << 32 | 0x02000000));
        game.name = text(one["appname"]);
        game.shortcut = true;
        game.last = qMax(game.last, count(one["lastplaytime"]));
        game.played = -1; // Steam doesn't count these
        game.options = Text::name(one["launchoptions"], 2000);
        game.folder = place(Entry::words(QString::fromUtf8(one["startdir"])).value(0));
        game.art = Library::opens(target);
        if (const QString prefix = home + u"/steamapps/compatdata/"_s + QString::number(app); Files::folder(prefix)) {
            game.prefix = prefix;
            game.proton = protonOf(prefix);
        }
        out.games << game;
    }
}

// ---- Heroic: Epic, GOG, Amazon and what was added there

void readHeroic(const Library::Launcher &launcher, Library::Found &out)
{
    const QString home = launcher.home;
    if (!Files::folder(home))
        return;
    const QJsonObject times = json(home + u"/store/timestamp.json"_s);
    for (const QString &watch : {u"/store"_s, u"/store_cache"_s, u"/gog_store"_s, u"/legendaryConfig/legendary"_s, u"/nile_config/nile"_s, u"/sideload_apps"_s})
        if (Files::folder(home + watch))
            out.watch << home + watch;
    const auto add = [&](const QString &runner, const QString &source, const QString &id, const QJsonObject &about, const QString &title, const QString &folder, qint64 size) {
        static const QRegularExpression plain(u"^[A-Za-z0-9._-]{1,200}$"_s);
        if (!plain.match(id).hasMatch() || out.games.size() >= MostGames)
            return;
        Game game;
        game.key = u"heroic:"_s + runner + u':' + id;
        game.source = source;
        game.home = home;
        const QJsonObject changed = about[u"overrides"_s].toObject();
        game.name = text(changed[u"title"_s]);
        if (game.name.isEmpty())
            game.name = text(about[u"title"_s]);
        if (game.name.isEmpty())
            game.name = Text::name(title.toUtf8());
        if (game.name.isEmpty())
            return;
        game.art = changed[u"art_square"_s].toString(about[u"art_square"_s].toString()).left(2000);
        if (!launcher.command.isEmpty())
            game.command = launcher.command + QStringList{u"heroic://launch?appName="_s + id + u"&runner="_s + runner};
        game.folder = place(folder);
        game.there = game.folder.isEmpty() || Files::folder(game.folder);
        game.size = size > 0 ? size : -1;
        const QJsonObject time = times[id].toObject();
        game.played = qint64(qMax(0., time[u"totalPlayed"_s].toDouble()) * 60);
        game.last = qMax(0LL, QDateTime::fromString(time[u"lastPlayed"_s].toString(), Qt::ISODate).toSecsSinceEpoch());
        const QJsonObject settings = json(home + u"/GamesConfig/"_s + id + u".json"_s)[id].toObject();
        if (const QString prefix = place(settings[u"winePrefix"_s].toString()); Files::folder(prefix) && about[u"install"_s][u"platform"_s] != u"linux"_s) {
            game.prefix = prefix;
            game.proton = text(settings[u"wineVersion"_s][u"name"_s]);
        }
        game.options = Text::name(settings[u"launcherArgs"_s].toString().toUtf8(), 2000);
        out.games << game;
    };
    const auto titles = [&](const QString &file, const QString &list) {
        QHash<QString, QJsonObject> out;
        const QJsonArray all = json(home + file)[list].toArray();
        for (const QJsonValue &one : all)
            out.insert(one[u"app_name"_s].toString(), one.toObject());
        return out;
    };

    const QJsonObject epic = json(home + u"/legendaryConfig/legendary/installed.json"_s);
    if (!epic.isEmpty()) {
        const auto about = titles(u"/store_cache/legendary_library.json"_s, u"library"_s);
        for (auto it = epic.begin(); it != epic.end(); ++it)
            if (!it.value()[u"is_dlc"_s].toBool())
                add(u"legendary"_s, u"epic"_s, it.key(), about.value(it.key()), it.value()[u"title"_s].toString(), it.value()[u"install_path"_s].toString(), it.value()[u"install_size"_s].toInteger());
    }
    const QJsonArray gog = json(home + u"/gog_store/installed.json"_s)[u"installed"_s].toArray();
    if (!gog.isEmpty()) {
        const auto about = titles(u"/store_cache/gog_library.json"_s, u"games"_s);
        for (const QJsonValue &one : gog)
            if (const QString id = one[u"appName"_s].toString(); id != u"gog-redist" && !one[u"is_dlc"_s].toBool())
                add(u"gog"_s, u"gog"_s, id, about.value(id), {}, one[u"install_path"_s].toString(), one[u"install_size_bytes"_s].toInteger());
    }
    const QJsonArray amazon = QJsonDocument::fromJson(Files::read(home + u"/nile_config/nile/installed.json"_s, 32 << 20)).array();
    if (!amazon.isEmpty()) {
        const auto about = titles(u"/store_cache/nile_library.json"_s, u"library"_s);
        for (const QJsonValue &one : amazon)
            if (const QString id = one[u"id"_s].toString(); !id.isEmpty())
                add(u"nile"_s, u"amazon"_s, id, about.value(id), {}, one[u"path"_s].toString(), one[u"size"_s].toInteger());
    }
    const QJsonArray added = json(home + u"/sideload_apps/library.json"_s)[u"games"_s].toArray();
    for (const QJsonValue &one : added)
        if (one[u"is_installed"_s].toBool())
            add(u"sideload"_s, u"heroic"_s, one[u"app_name"_s].toString(), one.toObject(), {}, one[u"folder_name"_s].toString(), -1);
    // a prefix that several games use isn't the size of one of them
    QHash<QString, int> uses;
    for (const Game &game : std::as_const(out.games))
        if (!game.prefix.isEmpty())
            ++uses[game.prefix];
    for (Game &game : out.games)
        game.shared = game.shared || uses.value(game.prefix) > 1;
}

// ---- Lutris

// The database is copied into memory first. Opening the file itself could leave files beside it, or keep Lutris waiting.
QByteArray database(const QString &path)
{
    for (int i = 0; i < 3; ++i) {
        const QFileInfo before(path);
        if (QFileInfo::exists(path + u"-journal"_s) && QFileInfo(path + u"-journal"_s).size() > 0) { // somebody is writing
            usleep(100'000);
            continue;
        }
        bool good = false;
        QByteArray out = Files::read(path, Files::Most, &good);
        const QFileInfo after(path);
        if (good && before.lastModified() == after.lastModified() && before.size() == after.size() && out.size() == after.size() && out.startsWith("SQLite format 3") && out.size() >= 100) {
            if (out[18] == 2) // with a journal of the other kind, which a copy doesn't have
                out[18] = out[19] = 1;
            return out;
        }
    }
    return {};
}

bool query(const QByteArray &data, const char *question, const std::function<void(sqlite3_stmt *)> &row)
{
    sqlite3 *db = nullptr;
    bool good = false;
    if (!data.isEmpty() && sqlite3_open_v2(":memory:", &db, SQLITE_OPEN_READWRITE | SQLITE_OPEN_MEMORY | SQLITE_OPEN_PRIVATECACHE, nullptr) == SQLITE_OK) {
        sqlite3_db_config(db, SQLITE_DBCONFIG_DEFENSIVE, 1, nullptr);
        sqlite3_db_config(db, SQLITE_DBCONFIG_TRUSTED_SCHEMA, 0, nullptr);
        sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_TRIGGER, 0, nullptr);
        sqlite3_db_config(db, SQLITE_DBCONFIG_ENABLE_VIEW, 0, nullptr); // Lutris has none; a hostile one could go on forever
        sqlite3_limit(db, SQLITE_LIMIT_LENGTH, 1 << 20);
        int left = 2000;
        sqlite3_progress_handler(db, 100'000, [](void *left) { return int(--*static_cast<int *>(left) < 0); }, &left);
        sqlite3_stmt *statement = nullptr;
        if (sqlite3_deserialize(db, "main", reinterpret_cast<uchar *>(const_cast<char *>(data.constData())), data.size(), data.size(), SQLITE_DESERIALIZE_READONLY) == SQLITE_OK && sqlite3_prepare_v2(db, question, -1, &statement, nullptr) == SQLITE_OK) {
            int step = 0, rows = 0;
            while ((step = sqlite3_step(statement)) == SQLITE_ROW && ++rows < MostGames)
                row(statement);
            good = step == SQLITE_DONE;
        }
        sqlite3_finalize(statement);
    }
    sqlite3_close(db);
    return good;
}
QByteArray column(sqlite3_stmt *row, int at)
{
    const auto *bytes = static_cast<const char *>(sqlite3_column_blob(row, at));
    return bytes ? QByteArray(bytes, sqlite3_column_bytes(row, at)) : QByteArray();
}

void readLutris(const Library::Launcher &launcher, Library::Found &out)
{
    const QString file = launcher.home + u"/pga.db"_s;
    if (!QFile::exists(file))
        return;
    out.watch << file << launcher.home;
    const QByteArray copy = database(file);
    QSet<qint64> hidden;
    query(copy, "SELECT gc.game_id FROM games_categories gc JOIN categories c ON c.id = gc.category_id WHERE c.name = '.hidden'", [&](sqlite3_stmt *row) { hidden << sqlite3_column_int64(row, 0); });
    query(copy, "SELECT id, name, slug, runner, directory, lastplayed, playtime, service, service_id, configpath FROM games WHERE installed = 1 AND name IS NOT NULL", [&](sqlite3_stmt *row) {
        const qint64 id = sqlite3_column_int64(row, 0);
        if (id < 1 || out.games.size() >= MostGames)
            return;
        Game game;
        game.key = u"lutris:"_s + QString::number(id);
        game.source = u"lutris"_s;
        game.home = launcher.home;
        game.name = text(column(row, 1));
        if (game.name.isEmpty())
            return;
        const QByteArray slug = column(row, 2), runner = column(row, 3), service = column(row, 7), number = column(row, 8);
        if (!launcher.command.isEmpty())
            game.command = launcher.command + QStringList{u"lutris:rungameid/"_s + QString::number(id)};
        game.folder = place(QString::fromUtf8(column(row, 4)));
        game.there = game.folder.isEmpty() || Files::folder(game.folder);
        game.last = qMax<qint64>(0, sqlite3_column_int64(row, 5));
        const double hours = sqlite3_column_double(row, 6);
        game.played = hours > 0 && hours < 1e6 ? qint64(hours * 3600) : 0;
        if (runner == "steam" && Library::isNumber(QString::fromLatin1(number)))
            game.art = u"steam:"_s + QString::fromLatin1(number); // it only starts the one of Steam
        else if (!slug.isEmpty() && !slug.contains('/'))
            game.url = QString::fromUtf8(slug);
        if (const QString about = QString::fromUtf8(column(row, 9)); runner == "wine" && !about.isEmpty() && !about.contains(u'/')) {
            const QString configs = launcher.home.contains(u"/.var/app/"_s) ? launcher.home.chopped(12) + u"/config/lutris"_s : config() + u"/lutris"_s; // "/data/lutris"
            for (const QString &folder : {launcher.home, configs}) {
                bool good = false;
                const QByteArray yaml = Files::read(folder + u"/games/"_s + about + u".yml"_s, 1 << 20, &good);
                if (!good)
                    continue;
                Files::yaml(yaml, [&](const Files::Path &path, const QByteArray &value) {
                    if (path == Files::Path{"game", "prefix"})
                        game.prefix = place(QString::fromUtf8(value));
                    else if (path == Files::Path{"game", "args"})
                        game.options = Text::name(value, 2000);
                    else if (path == Files::Path{"wine", "version"})
                        game.proton = text(value);
                });
                break;
            }
            if (!Files::folder(game.prefix))
                game.prefix.clear();
        }
        game.shared = hidden.contains(id); // for a moment, see read()
        out.games << game;
    });
}

// ---- Bottles

void readBottles(const Library::Launcher &launcher, Library::Found &out)
{
    const QString file = launcher.home + u"/library.yml"_s;
    if (!QFile::exists(file))
        return;
    out.watch << file << launcher.home;
    QString bottles = launcher.home + u"/bottles"_s;
    Files::yaml(Files::read(launcher.home + u"/data.yml"_s, 1 << 20), [&](const Files::Path &path, const QByteArray &value) {
        if (path == Files::Path{"custom_bottles_path"} && !place(QString::fromUtf8(value)).isEmpty())
            bottles = place(QString::fromUtf8(value));
    });
    QMap<QByteArray, QHash<QByteArray, QString>> all;
    Files::yaml(Files::read(file, 16 << 20), [&](const Files::Path &path, const QByteArray &value) {
        if (path.size() == 2 && all.size() < 5000)
            all[path[0]][path[1]] = QString::fromUtf8(value);
        else if (path.size() == 3 && path[1] == "bottle")
            all[path[0]]["bottle/" + path[2]] = QString::fromUtf8(value);
    });
    for (const auto &one : std::as_const(all)) {
        static const QRegularExpression plain(u"^[A-Za-z0-9._-]{1,100}$"_s);
        const QString id = one["id"], name = one["name"], bottle = one["bottle/name"], inside = one["bottle/path"];
        if (!plain.match(id).hasMatch() || name.isEmpty() || bottle.isEmpty() || name.contains(QChar(0)) || bottle.contains(QChar(0)))
            continue;
        Game game;
        game.key = u"bottles:"_s + id;
        game.source = u"bottles"_s;
        game.home = launcher.home;
        game.name = Text::name(name.toUtf8());
        if (!launcher.command.isEmpty()) // "--bottle=" and not a word of its own: a name may begin with "-"
            game.command = launcher.command + QStringList{u"run"_s, u"--bottle="_s + bottle, u"--program="_s + name};
        if (!inside.isEmpty() && !inside.contains(u'/') && inside != u".." && inside != u".") {
            const QString prefix = bottles + u'/' + inside;
            if (Files::folder(prefix)) {
                game.prefix = prefix;
                game.shared = true; // a bottle can have many programs
                Files::yaml(Files::read(prefix + u"/bottle.yml"_s, 4 << 20), [&](const Files::Path &path, const QByteArray &value) {
                    if (path == Files::Path{"Runner"})
                        game.proton = text(value);
                });
            }
            game.there = !game.prefix.isEmpty();
            if (const QString picture = one["thumbnail"]; picture.startsWith(u"grid:"_s) && !picture.contains(u'/'))
                game.art = prefix + u"/grids/"_s + picture.sliced(5);
        }
        out.games << game;
    }
}

// ---- the applications menu

void readMenu(Library::Found &out)
{
    // launchers and helpers call themselves games too
    static const QSet<QString> launchers{u"steam"_s, u"com.valvesoftware.Steam"_s, u"steam_steam"_s, u"heroic"_s, u"com.heroicgameslauncher.hgl"_s, u"lutris"_s, u"net.lutris.Lutris"_s, u"net.lutris.Lutris1"_s, u"com.usebottles.bottles"_s,
        u"page.kramo.Cartridges"_s, u"protontricks"_s, u"com.github.Matoking.protontricks"_s, u"io.itch.itch"_s, u"net.davidotek.pupgui2"_s, u"gamescope"_s, u"mangohud"_s, u"com.usebottles.bottles.desktop"_s, QStringLiteral(APP_ID)};
    QSet<QString> met;
    const QLocale locale;
    for (const QString &folder : Library::menus()) {
        if (!Files::folder(folder))
            continue;
        out.watch << folder;
        QDirIterator files(folder, {u"*.desktop"_s}, QDir::Files, QDirIterator::Subdirectories);
        for (int seen = 0; files.hasNext() && seen < 20'000 && out.games.size() < MostGames; ++seen) {
            const QString file = files.next(), id = file.sliced(folder.size() + 1).chopped(8).replace(u'/', u'-');
            if (met.contains(id))
                continue;
            met << id; // the first one hides the others
            const Entry entry = Entry::read(file, id, locale);
            if (!entry.shown || !entry.categories.contains(u"Game"_s) || launchers.contains(id) || entry.categories.contains(u"PackageManager"_s) || (!entry.tryExec.isEmpty() && Entry::program(entry.tryExec).isEmpty()))
                continue;
            Game game;
            game.key = u"desktop:"_s + id;
            game.source = entry.flatpak.isEmpty() ? u"desktop"_s : u"flatpak"_s;
            game.name = entry.name;
            game.icon = entry.icon.left(1000);
            game.command = entry.command;
            game.terminal = entry.terminal;
            game.path = place(entry.path);
            game.art = Library::opens(entry.command);
            if (static const QRegularExpression app(u"^[A-Za-z0-9._-]{3,255}$"_s); app.match(entry.flatpak).hasMatch()) {
                if (const QString own = QDir::homePath() + u"/.var/app/"_s + entry.flatpak; Files::folder(own))
                    game.prefix = own;
                for (const QString &root : {data() + u"/flatpak/app/"_s, u"/var/lib/flatpak/app/"_s})
                    if (Files::folder(root + entry.flatpak + u"/current/active/files"_s))
                        game.folder = root + entry.flatpak + u"/current/active/files"_s;
            }
            out.games << game;
        }
    }
}

void readOwn(const Shelf &shelf, Library::Found &out)
{
    for (const Shelf::Own &one : shelf.own) {
        Game game;
        game.key = u"own:"_s + one.id;
        game.source = u"own"_s;
        game.name = Text::name(one.name.toUtf8());
        game.options = one.arguments;
        game.folder = place(one.folder.isEmpty() ? QFileInfo(one.program).path() : one.folder);
        game.path = game.folder;
        game.there = QFileInfo::exists(one.program);
        game.command = QStringList{one.program} + Entry::words(one.arguments);
        if (one.program.endsWith(u".exe"_s, Qt::CaseInsensitive))
            game.command.prepend(u"wine"_s);
        if (!game.name.isEmpty())
            out.games << game;
    }
}
}

QJsonObject Game::json() const
{
    QJsonObject out{{u"key"_s, key}, {u"source"_s, source}, {u"home"_s, home}, {u"name"_s, name}, {u"icon"_s, icon}, {u"folder"_s, folder}, {u"art"_s, art}, {u"url"_s, url}, {u"size"_s, size}, {u"played"_s, played}, {u"last"_s, last}};
    if (!there)
        out[u"there"_s] = false;
    if (shortcut)
        out[u"shortcut"_s] = true;
    return out;
}

Game Game::from(const QJsonObject &json)
{
    Game out;
    out.key = json[u"key"_s].toString();
    out.source = json[u"source"_s].toString();
    out.home = json[u"home"_s].toString();
    out.name = json[u"name"_s].toString();
    out.icon = json[u"icon"_s].toString();
    out.folder = json[u"folder"_s].toString();
    out.art = json[u"art"_s].toString();
    out.url = json[u"url"_s].toString();
    out.size = json[u"size"_s].toInteger(-1);
    out.played = json[u"played"_s].toInteger(-1);
    out.last = json[u"last"_s].toInteger();
    out.there = json[u"there"_s].toBool(true);
    out.shortcut = json[u"shortcut"_s].toBool();
    return out;
}

bool Library::isNumber(const QString &text)
{
    return !text.isEmpty() && text.size() <= 20 && std::ranges::all_of(text, [](QChar c) { return c >= u'0' && c <= u'9'; });
}

QList<Library::Launcher> Library::steam()
{
    const QString own = QDir::homePath();
    QList<Launcher> out;
    // ~/.steam/root is where Steam says that it is; it is also found where it usually is
    QString native_ = QFileInfo(own + u"/.steam/root"_s).canonicalFilePath();
    if (native_.isEmpty() || !Files::folder(native_ + u"/steamapps"_s))
        native_ = data() + u"/Steam"_s;
    out.append({native_, native(u"steam"_s)});
    out.append({own + u"/.var/app/com.valvesoftware.Steam/.local/share/Steam"_s, flatpak(u"com.valvesoftware.Steam"_s)});
    out.append({own + u"/snap/steam/common/.local/share/Steam"_s, Files::folder(u"/snap/steam"_s) || Files::folder(u"/var/lib/snapd/snap/steam"_s) ? QStringList{u"snap"_s, u"run"_s, u"steam"_s} : QStringList()});
    return out;
}
QList<Library::Launcher> Library::heroic()
{
    return {{config() + u"/heroic"_s, native(u"heroic"_s)}, {QDir::homePath() + u"/.var/app/com.heroicgameslauncher.hgl/config/heroic"_s, flatpak(u"com.heroicgameslauncher.hgl"_s)}};
}
QList<Library::Launcher> Library::lutris()
{
    return {{data() + u"/lutris"_s, native(u"lutris"_s)}, {QDir::homePath() + u"/.var/app/net.lutris.Lutris/data/lutris"_s, flatpak(u"net.lutris.Lutris"_s)}};
}
QList<Library::Launcher> Library::bottles()
{
    return {{data() + u"/bottles"_s, native(u"bottles-cli"_s)}, {QDir::homePath() + u"/.var/app/com.usebottles.bottles/data/bottles"_s, flatpak(u"com.usebottles.bottles"_s, u"bottles-cli"_s)}};
}

QStringList Library::menus()
{
    QStringList out = QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation);
    for (const QString &more : {data() + u"/flatpak/exports/share/applications"_s, u"/var/lib/flatpak/exports/share/applications"_s})
        if (!out.contains(more))
            out << more;
    return out;
}

QList<QByteArray> Library::steamFolders(const QString &home)
{
    QList<QByteArray> out{QFile::encodeName(home)};
    QSet<QString> met{QFileInfo(home).canonicalFilePath()};
    Files::vdf(Files::read(home + u"/steamapps/libraryfolders.vdf"_s), [&](const Files::Path &path, const QByteArray &value) {
        if (path.size() != 3 || path[2] != "path" || out.size() > 100)
            return;
        const QString real = QFileInfo(QFile::decodeName(value)).canonicalFilePath();
        if (real.isEmpty() ? !out.contains(value) : !met.contains(real))
            out << value;
        met << real;
    });
    return out;
}

QString Library::opens(const QStringList &command)
{
    const QString program = QFileInfo(command.value(0)).fileName(), all = command.join(u' ');
    for (const QString &word : command) {
        if (word.startsWith(u"steam://rungameid/"_s) || word.startsWith(u"steam://run/"_s)) {
            const QString id = word.section(u'/', 3, 3);
            return isNumber(id) ? u"steam:"_s + id : u"?"_s;
        }
        if (word.startsWith(u"heroic://launch"_s)) {
            const QUrl url(word);
            const QUrlQuery query(url);
            const QStringList parts = url.path().split(u'/', Qt::SkipEmptyParts);
            const QString id = parts.isEmpty() ? query.queryItemValue(u"appName"_s) : parts.last(), runner = parts.isEmpty() ? query.queryItemValue(u"runner"_s) : parts.size() > 1 ? parts[0] : QString();
            return id.isEmpty() ? u"?"_s : u"heroic:"_s + runner + u':' + id;
        }
        if (word.startsWith(u"lutris:rungameid/"_s))
            return isNumber(word.sliced(17)) ? u"lutris:"_s + word.sliced(17) : u"?"_s;
        if (word.startsWith(u"lutris:"_s))
            return u"?"_s;
    }
    if (const qsizetype at = command.indexOf(u"-applaunch"_s); at > 0 && isNumber(command.value(at + 1)) && all.contains(u"team"_s))
        return u"steam:"_s + command[at + 1];
    if (program == u"bottles-cli" || all.contains(u"--command=bottles-cli"_s) || all.contains(u"bottles:run"_s))
        return u"?bottles"_s;
    return {};
}

Library::Found Library::read(const Shelf &shelf, const QList<Game> &before)
{
    Found out;
    QHash<QString, Game> old;
    for (const Game &game : before)
        old.insert(game.key, game);
    for (const Launcher &one : steam())
        readSteam(one, old, out);
    for (const Launcher &one : heroic())
        readHeroic(one, out);
    QSet<QString> hidden; // by Lutris
    for (const Launcher &one : lutris()) {
        const qsizetype from = out.games.size();
        readLutris(one, out);
        for (Game &game : out.games.sliced(from))
            if (game.shared)
                hidden << game.key;
        for (qsizetype i = from; i < out.games.size(); ++i)
            out.games[i].shared = false;
    }
    for (const Launcher &one : bottles())
        readBottles(one, out);
    readMenu(out);
    readOwn(shelf, out);

    // What only opens a game of another launcher isn't a game of its own.
    QSet<QString> keys, names;
    for (const Game &game : std::as_const(out.games)) {
        keys << game.key;
        if (game.source == u"bottles")
            names << game.name;
    }
    const auto twin = [&](const Game &game) {
        if (game.source != u"lutris" && game.source != u"desktop" && game.source != u"flatpak" && !game.shortcut)
            return false;
        if (game.art.isEmpty() || game.art.startsWith(u'/'))
            return false;
        if (game.art == u"?bottles")
            return names.contains(game.name) || !game.shortcut;
        if (game.art.startsWith(u"heroic::"_s)) // without the store
            return std::ranges::any_of(keys, [end = game.art.sliced(7)](const QString &key) { return key.startsWith(u"heroic:"_s) && key.endsWith(end); }) || !game.shortcut;
        return keys.contains(game.art) || (!game.shortcut && game.source != u"lutris"); // a menu entry of a game that is gone does nothing
    };
    QSet<QString> met;
    out.games.removeIf([&](const Game &game) {
        if (twin(game) || met.contains(game.key) || hidden.contains(game.key))
            return true;
        met << game.key;
        return false;
    });
    out.watch.removeDuplicates();
    return out;
}

static QString memory() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + u"/waldrich-games/library.json"_s; }

QList<Game> Library::remembered()
{
    QList<Game> out;
    const QJsonArray all = json(memory())[u"games"_s].toArray();
    for (const QJsonValue &one : all)
        if (const Game game = Game::from(one.toObject()); !game.key.isEmpty() && !game.name.isEmpty())
            out << game;
    return out;
}

void Library::remember(const QList<Game> &games)
{
    QJsonArray all;
    for (const Game &game : games)
        all << game.json();
    const QByteArray text = QJsonDocument(QJsonObject{{u"games"_s, all}}).toJson(QJsonDocument::Compact);
    if (Files::read(memory()) == text)
        return;
    QDir().mkpath(QFileInfo(memory()).path());
    QSaveFile file(memory());
    if (file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && file.write(text) == text.size())
        file.commit();
}

QStringList Library::command(const Game &game, const QString &what)
{
    if (game.command.isEmpty() || what == u"start")
        return game.command;
    if (game.source == u"steam") {
        const QString id = game.key.sliced(6);
        const QStringList steam = game.command.first(game.command.size() - 1);
        if (what == u"launcher" || (game.shortcut && what == u"uninstall"))
            return steam + QStringList{u"steam://nav/games/details/"_s + id};
        if (what == u"uninstall" || (what == u"properties" && !game.shortcut))
            return steam + QStringList{(what == u"uninstall" ? u"steam://uninstall/"_s : u"steam://gameproperties/"_s) + id};
        return {};
    }
    if (what == u"properties")
        return {};
    if (game.key.startsWith(u"heroic:"_s) || game.source == u"lutris") // neither has a link for it: its window has
        return game.command.first(game.command.size() - 1);
    if (game.source == u"bottles") {
        for (const Launcher &one : bottles())
            if (one.home == game.home)
                return one.command.value(0) == u"flatpak" ? QStringList{u"flatpak"_s, u"run"_s, u"com.usebottles.bottles"_s} : QStringList{u"bottles"_s};
    }
    return {};
}

// ---- the shelf

QString Shelf::folder() { return data() + u"/waldrich-games"_s; }

Shelf Shelf::read()
{
    Shelf out;
    const QString path = folder() + u"/shelf.json"_s;
    if (!QFile::exists(path))
        return out;
    const QJsonDocument document = QJsonDocument::fromJson(Files::read(path));
    if (!document.isObject()) {
        out.broken = true;
        return out;
    }
    const QJsonObject json = document.object(), marks = json[u"marks"_s].toObject();
    for (auto it = marks.begin(); it != marks.end(); ++it)
        out.marks.insert(it.key(), {it.value()[u"favourite"_s].toBool(), it.value()[u"hidden"_s].toBool(), it.value()[u"cover"_s].toString()});
    const QJsonArray own = json[u"own"_s].toArray();
    for (const QJsonValue &one : own)
        if (const Own game{one[u"id"_s].toString(), one[u"name"_s].toString(), one[u"program"_s].toString(), one[u"arguments"_s].toString(), one[u"folder"_s].toString()}; !game.id.isEmpty())
            out.own << game;
    out.choices = json[u"choices"_s].toObject();
    return out;
}

bool Shelf::change(const std::function<void(Shelf &)> &how)
{
    if (!QDir().mkpath(folder()))
        return false;
    chmod(QFile::encodeName(folder()).constData(), 0700);
    const int lock = open(QFile::encodeName(folder() + u"/lock"_s).constData(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (lock < 0)
        return false;
    bool good = flock(lock, LOCK_EX) == 0;
    Shelf shelf = read();
    good = good && !shelf.broken;
    if (good) {
        how(shelf);
        QJsonObject marks;
        for (auto it = shelf.marks.cbegin(); it != shelf.marks.cend(); ++it)
            if (it->favourite || it->hidden || !it->cover.isEmpty())
                marks[it.key()] = QJsonObject{{u"favourite"_s, it->favourite}, {u"hidden"_s, it->hidden}, {u"cover"_s, it->cover}};
        QJsonArray own;
        for (const Own &one : std::as_const(shelf.own))
            own << QJsonObject{{u"id"_s, one.id}, {u"name"_s, one.name}, {u"program"_s, one.program}, {u"arguments"_s, one.arguments}, {u"folder"_s, one.folder}};
        const QByteArray text = QJsonDocument(QJsonObject{{u"marks"_s, marks}, {u"own"_s, own}, {u"choices"_s, shelf.choices}}).toJson(QJsonDocument::Compact);
        QSaveFile file(folder() + u"/shelf.json"_s);
        good = file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && file.write(text) == text.size() && file.commit();
    }
    close(lock);
    return good;
}
