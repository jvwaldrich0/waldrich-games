// SPDX-License-Identifier: GPL-3.0-or-later
#include "entry.h"
#include "files.h"
#include "lab.h"
#include "start.h"
#include "text.h"

#include <QRandomGenerator>
#include <sys/inotify.h>
#include <unistd.h>

class TestLibrary : public QObject
{
    Q_OBJECT

    static QHash<QString, Game> read(const Shelf &shelf = {}, const QList<Game> &before = {})
    {
        QHash<QString, Game> out;
        for (const Game &game : Library::read(shelf, before).games) {
            if (out.contains(game.key))
                qFatal("twice: %s", qPrintable(game.key));
            out[game.key] = game;
        }
        return out;
    }
    static void all()
    {
        Lab::addSteam();
        Lab::addHeroic();
        QVERIFY(Lab::addLutris());
        Lab::addBottles();
        Lab::addMenu();
    }

private Q_SLOTS:
    void initTestCase() { QVERIFY(Lab::make()); }
    void init() { Lab::clean(); }

    void onlyTheInventedHome()
    {
        QCOMPARE(QDir::homePath(), Lab::home);
        for (const auto &place : {QStandardPaths::GenericDataLocation, QStandardPaths::GenericConfigLocation, QStandardPaths::GenericCacheLocation})
            QVERIFY(QStandardPaths::writableLocation(place).startsWith(Lab::home));
        for (const QString &name : {u"steam"_s, u"heroic"_s, u"lutris"_s, u"flatpak"_s})
            QCOMPARE(Entry::program(name), Lab::bin + u'/' + name); // the stand-in, and not the one that is installed
    }

    void nothingAtAll()
    {
        QCOMPARE(read().size(), 0);
        QVERIFY(!QDir(Lab::home + u"/.local"_s).exists()); // and nothing was made
    }

    void steam()
    {
        Lab::addSteam();
        auto games = read();
        QCOMPARE(games.size(), 3 + 1); // the shortcut to Lutris stays, Lutris isn't there
        const Game harbour = games[u"steam:1001"_s];
        QCOMPARE(harbour.name, u"Paper Harbour"_s);
        QCOMPARE(harbour.played, 5400);
        QCOMPARE(harbour.last, 1700000000);
        QCOMPARE(harbour.size, 5000);
        QCOMPARE(harbour.options, u"gamemoderun %command% -w"_s);
        QCOMPARE(harbour.proton, u"9.0-4"_s);
        QCOMPARE(harbour.prefix, Lab::steam() + u"/steamapps/compatdata/1001"_s);
        QCOMPARE(harbour.folder, Lab::steam() + u"/steamapps/common/Paper Harbour"_s);
        QCOMPARE(harbour.command, (QStringList{u"steam"_s, u"steam://rungameid/1001"_s}));
        QVERIFY(harbour.ready && harbour.there);
        QCOMPARE(games[u"steam:1002"_s].name, u"Lantern \"Deep\""_s);
        QVERIFY(!games[u"steam:1002"_s].ready); // it is being downloaded
        const Game kite = games[u"steam:"_s + QString::number(quint64(3000000001u) << 32 | 0x02000000)];
        QCOMPARE(kite.name, u"Kite Valley"_s);
        QVERIFY(kite.shortcut);
        QCOMPARE(kite.last, 1700000500);
        QCOMPARE(kite.played, -1);

        // on a disk that isn't there: only what was seen before has a name
        Game old;
        old.key = u"steam:1009"_s;
        old.name = u"Far Bell"_s;
        games = read({}, {old});
        QCOMPARE(games.size(), 5);
        QCOMPARE(games[u"steam:1009"_s].name, u"Far Bell"_s);
        QVERIFY(!games[u"steam:1009"_s].there);
        QCOMPARE(games[u"steam:1009"_s].size, 9000);
    }

    void liars()
    {
        Lab::addSteam();
        const auto manifest = [](int file, const QByteArray &id, const QByteArray &folder) { Lab::write(Lab::steam() + u"/steamapps/appmanifest_%1.acf"_s.arg(file), "\"AppState\" { \"appid\" \"" + id + "\" \"name\" \"Liar\" \"StateFlags\" \"4\" \"installdir\" \"" + folder + "\" }"); };
        manifest(1201, "1202", "a"); // another game than its file
        manifest(1203, "1203", "../../../secret");
        manifest(1204, "1204", "..");
        Lab::write(Lab::home + u"/.local/share/bottles/library.yml"_s, "a:\n  id: 'x; rm'\n  name: Liar\n  bottle: {name: B, path: B}\n");
        const auto games = read();
        QVERIFY(!games.contains(u"steam:1201"_s) && !games.contains(u"steam:1202"_s) && !games.contains(u"bottles:x; rm"_s));
        QCOMPARE(games[u"steam:1203"_s].name, u"Liar"_s);
        QVERIFY(games[u"steam:1203"_s].folder.isEmpty() && games[u"steam:1204"_s].folder.isEmpty());
        for (const char *bad : {"", "12a", "-1", "1 2", "1/2", "123456789012345678901", "\u0967"})
            QVERIFY2(!Library::isNumber(QString::fromUtf8(bad)), bad);
        QVERIFY(Library::isNumber(u"12884901888033554432"_s));
        Lab::write(Lab::menu() + u"/open.desktop"_s, "[Desktop Entry]\nType=Application\nName=Open\nCategories=Game;\nExec=tiles \"a\n");
        QVERIFY(!read().contains(u"desktop:open"_s)); // a quote is left open: nobody knows what it means
        // what can't be seen, or turns the letters after it around
        QCOMPARE(Text::name("a\u200bb\u202ec\nd"), u"a<U+200B>b<U+202E>c\u240ad"_s);
        // no end of levels, and no file that isn't one or is too big
        QVERIFY(!Files::vdf(QByteArray("\"a\"{").repeated(100) + QByteArray("}").repeated(100), [](const Files::Path &, const QByteArray &) {}));
        const QString path = Lab::home + u"/pipe"_s;
        QCOMPARE(mkfifo(QFile::encodeName(path).constData(), 0600), 0);
        QCOMPARE(Files::open(path), -1);
        QCOMPARE(Files::open(u"/dev/null"_s), -1);
        Lab::write(Lab::home + u"/ten"_s, "0123456789");
        QCOMPARE(Files::open(Lab::home + u"/ten"_s, 9), -1);
    }

    void steamThroughALinkOnce()
    {
        Lab::addSteam();
        QDir().mkpath(Lab::home + u"/.steam"_s);
        QVERIFY(QFile::link(Lab::steam(), Lab::home + u"/.steam/root"_s));
        QFile::link(Lab::steam(), Lab::home + u"/again"_s);
        QFile file(Lab::steam() + u"/steamapps/libraryfolders.vdf"_s);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QByteArray text = file.readAll();
        text.replace(QFile::encodeName(Lab::home) + "/disk/Games", QFile::encodeName(Lab::home) + "/again");
        file.resize(0);
        file.seek(0);
        file.write(text);
        file.close();
        QCOMPARE(Library::steamFolders(Lab::steam()).size(), 2); // itself, and the one that is gone
        read();
    }

    void filesWithTokensStayClosed()
    {
        all();
        const int notes = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        for (const char *name : {"/config/loginusers.vdf", "/config/config.vdf"})
            QVERIFY(inotify_add_watch(notes, (QFile::encodeName(Lab::steam()) + name).constData(), IN_OPEN | IN_ACCESS) > 0);
        QVERIFY(!read().isEmpty());
        char buffer[4096];
        QCOMPARE(::read(notes, buffer, sizeof buffer), -1);
        QFile token(Lab::steam() + u"/config/config.vdf"_s);
        QVERIFY(token.open(QIODevice::ReadOnly)); // and this would have been seen
        QVERIFY(::read(notes, buffer, sizeof buffer) > 0);
        close(notes);
    }

    void heroic()
    {
        Lab::addHeroic();
        auto games = read();
        QCOMPARE(games.size(), 4);
        const Game comet = games[u"heroic:legendary:Comet1"_s];
        QCOMPARE(comet.name, u"Comet Post"_s);
        QCOMPARE(comet.source, u"epic"_s);
        QCOMPARE(comet.played, 750);
        QCOMPARE(comet.last, QDateTime(QDate(2025, 2, 3), QTime(4, 5, 6), QTimeZone::UTC).toSecsSinceEpoch());
        QCOMPARE(comet.art, u"https://cdn1.epicgames.com/a.jpg"_s);
        QCOMPARE(comet.command, (QStringList{u"heroic"_s, u"heroic://launch?appName=Comet1&runner=legendary"_s}));
        QVERIFY(comet.there);
        QVERIFY(!games[u"heroic:gog:2002"_s].there);
        QCOMPARE(games[u"heroic:nile:amzn1.x"_s].source, u"amazon"_s);
        QCOMPARE(games[u"heroic:sideload:side1"_s].source, u"heroic"_s);
    }

    void lutris()
    {
        QVERIFY(Lab::addLutris());
        const QByteArray before = Lab::print(Lab::lutris());
        auto games = read();
        QCOMPARE(games.size(), 2); // without the hidden one; the one of Steam stays, Steam isn't there
        const Game moss = games[u"lutris:5"_s];
        QCOMPARE(moss.name, u"Moss Signal"_s);
        QCOMPARE(moss.played, 5400);
        QCOMPARE(moss.proton, u"wine-ge-8-26"_s);
        QCOMPARE(moss.options, u"-a -b"_s);
        QCOMPARE(moss.prefix, Lab::home + u"/Games/moss"_s);
        QCOMPARE(moss.command, (QStringList{u"lutris"_s, u"lutris:rungameid/5"_s}));
        QCOMPARE(Lab::print(Lab::lutris()), before);
        // Lutris has it open and is in the middle of writing: it goes on undisturbed, and what was there is read
        sqlite3 *db = nullptr;
        QCOMPARE(sqlite3_open(QFile::encodeName(Lab::lutris() + u"/pga.db"_s).constData(), &db), SQLITE_OK);
        QCOMPARE(sqlite3_exec(db, "BEGIN IMMEDIATE; UPDATE games SET name = 'Moss Two' WHERE id = 5", nullptr, nullptr, nullptr), SQLITE_OK);
        read();
        QCOMPARE(sqlite3_exec(db, "COMMIT", nullptr, nullptr, nullptr), SQLITE_OK);
        sqlite3_close(db);
        QCOMPARE(read()[u"lutris:5"_s].name, u"Moss Two"_s);
        // with a write-ahead log
        QVERIFY(Lab::sql(Lab::lutris() + u"/pga.db"_s, "PRAGMA journal_mode = WAL; UPDATE games SET name = 'Moss Three' WHERE id = 5"));
        QCOMPARE(read()[u"lutris:5"_s].name, u"Moss Three"_s);
    }

    void aDatabaseThatNeverEnds()
    {
        QVERIFY(Lab::sql(Lab::lutris() + u"/pga.db"_s, "CREATE VIEW games AS WITH RECURSIVE n(id) AS (SELECT 1 UNION ALL SELECT id FROM n) SELECT id, 'x' name, 'x' slug, 'x' runner, 'x' directory, 0 lastplayed, 0 playtime, '' service, '' service_id, '' configpath, id - 1 installed FROM n;"));
        QElapsedTimer timer;
        timer.start();
        QCOMPARE(read().size(), 0);
        QVERIFY(timer.elapsed() < 5000);
    }

    void bottles()
    {
        Lab::addBottles();
        auto games = read();
        QCOMPARE(games.size(), 2);
        const Game dunes = games[u"bottles:ab12"_s];
        QCOMPARE(dunes.name, u"Quiet Dunes"_s);
        QCOMPARE(dunes.proton, u"soda-9.0-1"_s);
        QCOMPARE(dunes.command, (QStringList{u"bottles-cli"_s, u"run"_s, u"--bottle=Games"_s, u"--program=Quiet Dunes"_s}));
        QCOMPARE(games[u"bottles:cd34"_s].command.last(), u"--program=--help"_s);
        QVERIFY(games[u"bottles:cd34"_s].prefix.isEmpty()); // "../.." isn't followed
    }

    void menuAndTwins()
    {
        all();
        auto games = read();
        const Game tiles = games[u"desktop:org.example.tiles"_s];
        QVERIFY(tiles.name == u"Tiles" || tiles.name == u"Azulejos");
        QCOMPARE(tiles.command, (QStringList{u"tiles"_s, u"--level"_s, u"one two"_s}));
        QCOMPARE(games[u"desktop:org.example.pond"_s].source, u"flatpak"_s);
        for (const QString &gone : {u"desktop:Paper Harbour"_s, u"desktop:Gone"_s, u"desktop:steam"_s, u"desktop:org.example.text"_s, u"desktop:org.example.none"_s, u"lutris:6"_s, u"steam:"_s + QString::number(quint64(3000000002u) << 32 | 0x02000000)})
            QVERIFY2(!games.contains(gone), qPrintable(gone));
        QCOMPARE(games.size(), 3 + 4 + 1 + 2 + 2);
    }

    void ownGames()
    {
        Lab::program(u"kite"_s);
        QVERIFY(Shelf::change([](Shelf &shelf) { shelf.own << Shelf::Own{u"a1"_s, u"Kite"_s, Lab::bin + u"/kite"_s, u"-x \"a b\" $(touch /tmp/no) ;ls"_s, {}}; shelf.marks[u"own:a1"_s].favourite = true; }));
        QVERIFY(!(QFile::permissions(Shelf::folder() + u"/shelf.json"_s) & (QFile::ReadGroup | QFile::ReadOther)));
        const Shelf shelf = Shelf::read();
        QVERIFY(shelf.marks[u"own:a1"_s].favourite);
        const Game kite = read(shelf)[u"own:a1"_s];
        QCOMPARE(kite.command, (QStringList{Lab::bin + u"/kite"_s, u"-x"_s, u"a b"_s, u"$(touch"_s, u"/tmp/no)"_s, u";ls"_s}));
        QVERIFY(kite.there);
        // a broken file is left as it is
        Lab::write(Shelf::folder() + u"/shelf.json"_s, "{\"marks\":");
        QVERIFY(Shelf::read().broken);
        QVERIFY(!Shelf::change([](Shelf &shelf) { shelf.marks.clear(); }));
        QCOMPARE(Files::read(Shelf::folder() + u"/shelf.json"_s), "{\"marks\":");
    }

    void words_data()
    {
        QTest::addColumn<QString>("line");
        QTest::addColumn<QStringList>("words");
        QTest::newRow("plain") << u"a b  c"_s << QStringList{u"a"_s, u"b"_s, u"c"_s};
        QTest::newRow("quotes") << u"a \"b c\" \"\" \"x\\\"y\\\\\""_s << QStringList{u"a"_s, u"b c"_s, QString(), u"x\"y\\"_s};
        QTest::newRow("shell") << u"a;b `c` $(d) | e > f"_s << QStringList{u"a;b"_s, u"`c`"_s, u"$(d)"_s, u"|"_s, u"e"_s, u">"_s, u"f"_s};
        QTest::newRow("nothing") << QString() << QStringList();
    }
    void words()
    {
        QFETCH(QString, line);
        QTEST(Entry::words(line), "words");
    }

    void asking()
    {
        all();
        const auto games = read();
        const auto ask = [&](const QString &key, const QString &what) { return Start::words(games[key], what, false).join(u' '); };
        QCOMPARE(ask(u"steam:1001"_s, u"uninstall"_s), u"steam steam://uninstall/1001"_s);
        QCOMPARE(ask(u"steam:1001"_s, u"properties"_s), u"steam steam://gameproperties/1001"_s);
        QCOMPARE(ask(u"steam:1001"_s, u"launcher"_s), u"steam steam://nav/games/details/1001"_s);
        QCOMPARE(ask(u"heroic:legendary:Comet1"_s, u"uninstall"_s), u"heroic"_s); // its window; it has no link for this
        QCOMPARE(ask(u"lutris:5"_s, u"uninstall"_s), u"lutris"_s);
        QCOMPARE(ask(u"desktop:org.example.tiles"_s, u"uninstall"_s), QString());
        QCOMPARE(ask(u"steam:1001"_s, u"rm"_s), QString());
        QVERIFY(!QFile::exists(Lab::log)); // nothing was started by any of this
        QFile::remove(Lab::bin + u"/lutris"_s);
        QCOMPARE(ask(u"lutris:5"_s, u"start"_s), QString());
        Lab::program(u"lutris"_s);
    }

    void nothingIsWritten()
    {
        all();
        const QByteArray before = Lab::print(Lab::home);
        QVERIFY(before.split(' ')[1].toInt() > 60);
        QVERIFY(read().size() == 12);
        QCOMPARE(Lab::print(Lab::home), before);
    }

    void remembered()
    {
        all();
        const auto games = Library::read({}).games;
        Library::remember(games);
        const auto again = Library::remembered();
        QCOMPARE(again.size(), games.size());
        for (qsizetype i = 0; i < games.size(); ++i)
            QCOMPARE(again[i].json(), games[i].json());
    }

    // Each file cut off at each place, with bytes changed, and other things in its place
    void broken()
    {
        const QStringList files{Lab::steam() + u"/steamapps/libraryfolders.vdf"_s, Lab::steam() + u"/steamapps/appmanifest_1001.acf"_s, Lab::steam() + u"/userdata/77/config/localconfig.vdf"_s, Lab::steam() + u"/userdata/77/config/shortcuts.vdf"_s, Lab::heroic() + u"/legendaryConfig/legendary/installed.json"_s, Lab::heroic() + u"/store/timestamp.json"_s, Lab::lutris() + u"/pga.db"_s, Lab::lutris() + u"/games/moss-1.yml"_s, Lab::home + u"/.local/share/bottles/library.yml"_s, Lab::menu() + u"/org.example.tiles.desktop"_s};
        QRandomGenerator random(7);
        for (const QString &path : files) {
            Lab::clean();
            all();
            const QByteArray whole = Files::read(path);
            QVERIFY2(!whole.isEmpty(), qPrintable(path));
            for (qsizetype i = 0; i < whole.size(); i += qMax<qsizetype>(1, whole.size() / 60)) {
                Lab::write(path, whole.first(i));
                QVERIFY(read().size() >= 3);
            }
            for (int i = 0; i < 60; ++i) {
                QByteArray text = whole;
                for (int j = 0; j < 4; ++j)
                    text[random.bounded(int(text.size()))] = char(random.bounded(256));
                Lab::write(path, text);
                QVERIFY(read().size() >= 3);
            }
            Lab::write(path, QByteArray(1 << 20, '{'));
            read();
            Lab::write(path, QByteArray("\"a\"{").repeated(300'000));
            read();
            QFile::remove(path);
            QCOMPARE(mkfifo(QFile::encodeName(path).constData(), 0600), 0); // reading this would wait forever
            read();
            QFile::remove(path);
            QVERIFY(QFile::link(u"/dev/zero"_s, path)); // and this has no end
            read();
            QFile::remove(path);
        }
    }
};

QTEST_GUILESS_MAIN(TestLibrary)
#include "tst_library.moc"
