// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "library.h"

#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <sqlite3.h>
#include <sys/stat.h>

using namespace Qt::StringLiterals;

// An invented home. The one of the person who runs the tests is never looked at, and no launcher that is installed can be
// started: the only programs that are found are the stand-ins that write down how they were called.
class Lab
{
public:
    static inline QString home, bin, log;
    static bool make()
    {
        static QTemporaryDir folder;
        if (!folder.isValid())
            return false;
        home = folder.path() + u"/ana"_s;
        bin = folder.path() + u"/bin"_s;
        log = folder.path() + u"/called"_s;
        for (const auto &[name, value] : {std::pair("HOME", home), std::pair("XDG_DATA_HOME", home + u"/.local/share"_s), std::pair("XDG_CONFIG_HOME", home + u"/.config"_s), std::pair("XDG_CACHE_HOME", home + u"/.cache"_s), std::pair("XDG_STATE_HOME", home + u"/.local/state"_s), std::pair("XDG_DATA_DIRS", home + u"/system"_s), std::pair("PATH", bin)})
            qputenv(name, QFile::encodeName(value));
        for (const char *name : {"QT_PLUGIN_PATH", "XDG_CONFIG_DIRS", "XDG_CURRENT_DESKTOP"})
            qunsetenv(name);
        QDir().mkpath(bin);
        for (const QString &name : {u"steam"_s, u"heroic"_s, u"lutris"_s, u"bottles-cli"_s, u"flatpak"_s})
            program(name);
        return true;
    }
    static void program(const QString &name, const QByteArray &body = {})
    {
        write(bin + u'/' + name, body.isEmpty() ? "#!/bin/sh\nprintf '%s\\n' \"" + name.toUtf8() + "\" \"$@\" >> " + QFile::encodeName(log) + "\n" : body);
        QFile::setPermissions(bin + u'/' + name, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    }
    static void write(const QString &path, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(path).path());
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(text) != text.size())
            qFatal("can't write %s", qPrintable(path));
    }
    static void clean()
    {
        QDir(home).removeRecursively();
        QDir().mkpath(home);
        QFile::remove(log);
    }
    static QByteArray print(const QString &folder) // of all names, contents and times in there
    {
        QCryptographicHash hash(QCryptographicHash::Sha256);
        QStringList all;
        QDirIterator files(folder, QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
        while (files.hasNext())
            all << files.next();
        all.sort();
        for (const QString &path : all) {
            struct stat about{};
            lstat(QFile::encodeName(path).constData(), &about);
            hash.addData(QFile::encodeName(path) + ' ' + QByteArray::number(about.st_mode) + ' ' + QByteArray::number(about.st_size) + ' ' + QByteArray::number(qint64(about.st_mtim.tv_sec)) + '.' + QByteArray::number(qint64(about.st_mtim.tv_nsec)) + '\n');
        }
        return hash.result().toHex() + ' ' + QByteArray::number(all.size());
    }

    // ---- Steam
    static QString steam() { return home + u"/.local/share/Steam"_s; }
    static QByteArray manifest(int id, const QByteArray &name, const QByteArray &folder, qint64 size, int state = 4)
    {
        return "\"AppState\"\n{\n\t\"appid\"\t\t\"" + QByteArray::number(id) + "\"\n\t\"Universe\"\t\t\"1\"\n\t\"name\"\t\t\"" + name + "\"\n\t\"StateFlags\"\t\t\"" + QByteArray::number(state) + "\"\n\t\"installdir\"\t\t\"" + folder + "\"\n\t\"SizeOnDisk\"\t\t\"" + QByteArray::number(size) + "\"\n\t\"UserConfig\"\n\t{\n\t\t\"name\"\t\t\"not this one\"\n\t}\n}\n";
    }
    static QByteArray number(const char *name, quint32 value)
    {
        return QByteArray(1, 2) + name + '\0' + QByteArray(reinterpret_cast<const char *>(&value), 4);
    }
    static QByteArray words(const char *name, const QByteArray &value) { return QByteArray(1, 1) + name + '\0' + value + '\0'; }
    static QByteArray shortcut(int at, quint32 id, const QByteArray &name, const QByteArray &exe, const QByteArray &options, quint32 last)
    {
        return QByteArray(1, 0) + QByteArray::number(at) + '\0' + number("appid", id) + words("AppName", name) + words("Exe", exe) + words("StartDir", "\"/opt/x\"") + words("LaunchOptions", options) + number("LastPlayTime", last) + QByteArray(1, 0) + "tags" + '\0' + words("0", "mine") + QByteArray(1, 8) + QByteArray(1, 8);
    }
    static void addSteam()
    {
        const QString steam = Lab::steam(), apps = steam + u"/steamapps"_s, other = home + u"/disk/Games"_s;
        write(apps + u"/libraryfolders.vdf"_s, "\"libraryfolders\"\n{\n\t\"0\"\n\t{\n\t\t\"path\"\t\t\"" + QFile::encodeName(steam) + "\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"1001\"\t\t\"5000\"\n\t\t}\n\t}\n\t\"1\"\n\t{\n\t\t\"path\"\t\t\"" + QFile::encodeName(other) + "\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"1002\"\t\t\"7000\"\n\t\t}\n\t}\n\t\"2\"\n\t{\n\t\t\"path\"\t\t\"" + QFile::encodeName(home) + "/gone/Games\"\n\t\t\"apps\"\n\t\t{\n\t\t\t\"1009\"\t\t\"9000\"\n\t\t\t\"1010\"\t\t\"1\"\n\t\t}\n\t}\n}\n");
        write(apps + u"/appmanifest_1001.acf"_s, manifest(1001, "Paper Harbour", "Paper Harbour", 5000));
        write(apps + u"/appmanifest_1500.acf"_s, manifest(1500, "Proton 9", "Proton 9", 100));
        write(apps + u"/common/Proton 9/toolmanifest.vdf"_s, "x");
        write(apps + u"/common/Paper Harbour/game"_s, "x");
        write(apps + u"/compatdata/1001/version"_s, "9.0-4\n");
        write(apps + u"/shadercache/1001/x"_s, "x");
        write(other + u"/steamapps/appmanifest_1002.acf"_s, manifest(1002, "Lantern \\\"Deep\\\"", "Lantern", 7000, 1026));
        write(steam + u"/userdata/77/config/localconfig.vdf"_s, "\"UserLocalConfigStore\"\n{\n\t\"Software\"\n\t{\n\t\t\"Valve\"\n\t\t{\n\t\t\t\"Steam\"\n\t\t\t{\n\t\t\t\t\"apps\"\n\t\t\t\t{\n\t\t\t\t\t\"1001\"\n\t\t\t\t\t{\n\t\t\t\t\t\t\"LastPlayed\"\t\t\"1700000000\"\n\t\t\t\t\t\t\"Playtime\"\t\t\"90\"\n\t\t\t\t\t\t\"LaunchOptions\"\t\t\"gamemoderun %command% -w\"\n\t\t\t\t\t}\n\t\t\t\t}\n\t\t\t}\n\t\t}\n\t}\n}\n");
        write(steam + u"/userdata/77/config/shortcuts.vdf"_s, QByteArray(1, 0) + "shortcuts" + '\0' + shortcut(0, 3000000001u, "Kite Valley", "\"/opt/x/kite\"", "-full", 1700000500) + shortcut(1, 3000000002u, "Moss again", "\"lutris\"", "lutris:rungameid/5", 0) + QByteArray(1, 8) + QByteArray(1, 8));
        write(steam + u"/config/loginusers.vdf"_s, "\"users\" { \"77\" { \"AccountName\" \"SECRETNAME\" } }");
        write(steam + u"/config/config.vdf"_s, "\"InstallConfigStore\" { \"token\" \"SECRETTOKEN\" }");
    }

    // ---- Heroic
    static QString heroic() { return home + u"/.config/heroic"_s; }
    static void addHeroic()
    {
        const QByteArray games = QFile::encodeName(home) + "/Games";
        QDir().mkpath(QFile::decodeName(games) + u"/Comet"_s);
        write(heroic() + u"/legendaryConfig/legendary/installed.json"_s, R"({"Comet1":{"app_name":"Comet1","title":"Comet Post","install_path":")" + games + R"(/Comet","install_size":3000,"is_dlc":false},"Extra":{"title":"Comet Hats","is_dlc":true},"bad id&x=1":{"title":"No"}})");
        write(heroic() + u"/store_cache/legendary_library.json"_s, R"({"library":[{"app_name":"Comet1","title":"Comet Post","art_square":"https://cdn1.epicgames.com/a.jpg"},{"app_name":"NotInstalled","title":"Never"}]})");
        write(heroic() + u"/gog_store/installed.json"_s, R"({"installed":[{"appName":"2002","install_path":"/nowhere/Fern","is_dlc":false},{"appName":"gog-redist"}]})");
        write(heroic() + u"/store_cache/gog_library.json"_s, R"({"games":[{"app_name":"2002","title":"Fern and Iron"}]})");
        write(heroic() + u"/nile_config/nile/installed.json"_s, R"([{"id":"amzn1.x","path":")" + games + R"(/Comet"}])");
        write(heroic() + u"/store_cache/nile_library.json"_s, R"({"library":[{"app_name":"amzn1.x","title":"Tin Orchard"}]})");
        write(heroic() + u"/sideload_apps/library.json"_s, R"({"games":[{"app_name":"side1","title":"Little Tram","is_installed":true},{"app_name":"side2","title":"Gone","is_installed":false}]})");
        write(heroic() + u"/store/timestamp.json"_s, R"({"Comet1":{"firstPlayed":"2025-01-01T00:00:00.000Z","lastPlayed":"2025-02-03T04:05:06.000Z","totalPlayed":12.5}})");
    }

    // ---- Lutris
    static QString lutris() { return home + u"/.local/share/lutris"_s; }
    static bool sql(const QString &file, const QByteArray &text)
    {
        QDir().mkpath(QFileInfo(file).path());
        sqlite3 *db = nullptr;
        const bool good = sqlite3_open(QFile::encodeName(file).constData(), &db) == SQLITE_OK && sqlite3_exec(db, text.constData(), nullptr, nullptr, nullptr) == SQLITE_OK;
        sqlite3_close(db);
        return good;
    }
    static bool addLutris()
    {
        write(lutris() + u"/games/moss-1.yml"_s, "game:\n  exe: x.exe\n  prefix: " + QFile::encodeName(home) + "/Games/moss\n  args: -a -b\nwine:\n  version: wine-ge-8-26\n");
        QDir().mkpath(home + u"/Games/moss"_s);
        return sql(lutris() + u"/pga.db"_s, "CREATE TABLE games (id INTEGER PRIMARY KEY, name TEXT, slug TEXT, runner TEXT, directory TEXT, installed INTEGER, lastplayed INTEGER, playtime REAL, service TEXT, service_id TEXT, configpath TEXT);"
                                            "CREATE TABLE categories (id INTEGER PRIMARY KEY, name TEXT); CREATE TABLE games_categories (game_id INTEGER, category_id INTEGER);"
                                            "INSERT INTO games VALUES (5,'Moss Signal','moss-signal','wine','/nowhere/moss',1,1690000000,1.5,NULL,NULL,'moss-1');"
                                            "INSERT INTO games VALUES (6,'Paper Harbour','paper','steam',NULL,1,1,2,'steam','1001','p');"
                                            "INSERT INTO games VALUES (7,'Not here','no','linux',NULL,0,1,2,NULL,NULL,'n');"
                                            "INSERT INTO games VALUES (8,'Secret one','s','linux',NULL,1,1,2,NULL,NULL,'n');"
                                            "INSERT INTO categories VALUES (1,'.hidden'); INSERT INTO games_categories VALUES (8,1);");
    }

    // ---- the rest
    static void addBottles()
    {
        const QString bottles = home + u"/.local/share/bottles"_s;
        write(bottles + u"/library.yml"_s, "ab12:\n  bottle:\n    name: Games\n    path: Games\n  icon: x\n  id: ab12\n  name: Quiet Dunes\n  thumbnail: grid:one.png\ncd34:\n  bottle: {name: Games, path: ../..}\n  id: cd34\n  name: --help\n");
        write(bottles + u"/bottles/Games/bottle.yml"_s, "Name: Games\nRunner: soda-9.0-1\nExternal_Programs: {}\n");
        write(bottles + u"/bottles/Games/grids/one.png"_s, "x");
    }
    static QByteArray entry(const QByteArray &name, const QByteArray &exec, const QByteArray &more = "Categories=Game;ArcadeGame;\n") { return "[Desktop Entry]\nType=Application\nName=" + name + "\nExec=" + exec + "\n" + more; }
    static QString menu() { return home + u"/.local/share/applications"_s; }
    static void addMenu()
    {
        program(u"tiles"_s);
        write(menu() + u"/org.example.tiles.desktop"_s, entry("Tiles", "tiles --level \"one two\" %U", "Name[pt]=Azulejos\nIcon=tiles\nCategories=Game;\n"));
        write(menu() + u"/Paper Harbour.desktop"_s, entry("Paper Harbour", "steam steam://rungameid/1001"));
        write(menu() + u"/Gone.desktop"_s, entry("Gone", "steam steam://rungameid/4242"));
        write(menu() + u"/steam.desktop"_s, entry("Steam", "steam %U"));
        write(menu() + u"/org.example.text.desktop"_s, entry("Text", "tiles", "Categories=Utility;\n"));
        write(menu() + u"/org.example.none.desktop"_s, entry("None", "tiles", "Categories=Game;\nNoDisplay=true\n"));
        write(menu() + u"/org.example.pond.desktop"_s, entry("Pond", "/usr/bin/flatpak run --branch=stable --arch=x86_64 --command=pond org.example.pond", "Categories=Game;\nX-Flatpak=org.example.pond\n"));
    }
};
