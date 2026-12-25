// SPDX-License-Identifier: GPL-3.0-or-later
#include "entry.h"
#include "files.h"
#include "keeper.h"
#include "lab.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusVirtualObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMutex>
#include <QProcess>
#include <QThread>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

// The desktop around the service: systemd, the notices of Plasma, the screen and GameMode, as far as it speaks with them.
class Around : public QDBusVirtualObject
{
public:
    QMutex mutex;
    QStringList said; // what was asked, in words
    bool others = false; // hold the screen
    uint next = 40;
    QSet<uint> notices, screens;

    QStringList take()
    {
        const QMutexLocker lock(&mutex);
        return std::exchange(said, {});
    }
    int held(bool screen)
    {
        const QMutexLocker lock(&mutex);
        return int((screen ? screens : notices).size());
    }
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        const QMutexLocker lock(&mutex);
        const QString name = message.member();
        const auto words = message.arguments();
        const bool screen = message.interface().contains(u"ScreenSaver"_s);
        QSet<uint> &held = screen ? screens : notices;
        if (name == u"StartTransientUnit") {
            QStringList out{words[0].toString()};
            const auto all = words[2].value<QDBusArgument>();
            all.beginArray();
            while (!all.atEnd()) {
                QString property;
                QDBusVariant value;
                all.beginStructure();
                all >> property >> value;
                all.endStructure();
                if (property == u"ExecStartEx") {
                    const auto list = value.variant().value<QDBusArgument>();
                    QString path;
                    QStringList command, flags;
                    list.beginArray();
                    list.beginStructure();
                    list >> path >> command >> flags;
                    list.endStructure();
                    list.endArray();
                    out << path << command << flags;
                } else {
                    out << property + u'=' + (value.variant().typeId() == QMetaType::QStringList ? value.variant().toStringList().join(u',') : value.variant().toString());
                }
            }
            all.endArray();
            said << out.join(u'|');
            return bus.send(message.createReply(QVariant::fromValue(QDBusObjectPath("/job/1"))));
        }
        if (name == u"Inhibit") {
            held << ++next;
            said << (screen ? u"screen "_s : u"notices "_s) + words[1].toString();
            return bus.send(message.createReply(next)) && (screen || tell(bus));
        }
        if (name == u"UnInhibit") {
            said << (screen ? u"screen free"_s : u"notices free"_s);
            if (!held.remove(words[0].toUInt()))
                said << u"WRONG NUMBER"_s;
            return screen || tell(bus);
        }
        if (name == u"HasInhibition")
            return bus.send(message.createReply(others && words[0].toUInt() == 4));
        if (name.endsWith(u"GameByPID"_s)) {
            said << name;
            return bus.send(message.createReply(0));
        }
        return false;
    }
    bool tell(const QDBusConnection &bus)
    {
        auto message = QDBusMessage::createSignal(u"/org/freedesktop/Notifications"_s, u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s);
        return bus.send(message << u"org.freedesktop.Notifications"_s << QVariantMap{{u"Inhibited"_s, !notices.isEmpty()}} << QStringList());
    }
};

// What Steam's program does: it lives until everything that was started under it has ended, also what let go of its parent
static int reaper(int argc, char **argv)
{
    prctl(PR_SET_CHILD_SUBREAPER, 1);
    if (fork() == 0) { // the launcher of the game
        if (fork() == 0) { // the game, which goes on alone
            setsid();
            usleep(useconds_t(atoi(argv[argc - 1])) * 1000);
            _exit(0);
        }
        _exit(0);
    }
    while (wait(nullptr) > 0) { }
    return 0;
}

class TestService : public QObject
{
    Q_OBJECT

    QThread thread;
    Around *around = nullptr;
    Spotter::Places places;

    QDBusConnection bus() { return QDBusConnection(u"around"_s); }
    static QJsonObject state(Keeper &keeper) { return QJsonDocument::fromJson(keeper.State().toUtf8()).object(); }
    static QStringList running(Keeper &keeper)
    {
        QStringList out;
        for (const QJsonValue &one : state(keeper)[u"running"_s].toArray())
            out << one[u"key"_s].toString();
        out.sort();
        return out;
    }
    static std::unique_ptr<QProcess> play(const QString &program, const QStringList &words, const QStringList &around = {})
    {
        auto out = std::make_unique<QProcess>();
        out->setEnvironment(QProcess::systemEnvironment() + around);
        out->start(program, words);
        out->waitForStarted();
        return out;
    }
    static QString reaperPath() { return Lab::steam() + u"/ubuntu12_32/reaper"_s; }
    std::unique_ptr<QProcess> steamGame(int id, int ms, const QStringList &more = {}) { return play(reaperPath(), QStringList{u"SteamLaunch"_s, u"AppId="_s + QString::number(id), u"--"_s} + more + QStringList{QString::number(ms)}); }
    void group(const QString &name, bool on)
    {
        const QString folder = places.groups + u'/' + name;
        if (on) {
            QDir().mkpath(folder + u"/.new"_s); // the kernel makes it with its files in one go
            Lab::write(folder + u"/cgroup.procs"_s, QByteArray::number(getpid()) + "\n");
        }
        QFile events(folder + u"/cgroup.events"_s);
        QVERIFY(events.open(QIODevice::ReadWrite));
        events.write(on ? "populated 1\n" : "populated 0\n");
    }

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(Lab::make());
        // The games of somebody who plays meanwhile, and those of the same test in another language, aren't of this one.
        qputenv("VITRO_GAMES_TEST", QByteArray::number(getpid()));
        places.only = "VITRO_GAMES_TEST=" + QByteArray::number(getpid());
        places.groups = Lab::home + u"/groups"_s;
        places.reapers = {reaperPath()};
        places.wrappers = {Lab::home + u"/wrapper/lutris-wrapper"_s};
        places.logs = {Lab::home + u"/.local/state/Heroic/logs/heroic.log"_s};
        places.after = {30, 150, 500};
        places.later = {100, 300, 600, 1000};
        around = new Around;
        thread.start();
        around->moveToThread(&thread);
        QMetaObject::invokeMethod(around, [this] {
            auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"around"_s);
            bus.registerVirtualObject(u"/"_s, around, QDBusConnection::SubPath);
            for (const char *name : {"org.freedesktop.systemd1", "org.freedesktop.Notifications", "org.freedesktop.ScreenSaver", "org.kde.Solid.PowerManagement", "com.feralinteractive.GameMode"})
                bus.registerService(QString::fromLatin1(name));
        }, Qt::BlockingQueuedConnection);
    }
    void cleanupTestCase()
    {
        thread.quit();
        thread.wait();
    }
    void init()
    {
        Lab::clean();
        Lab::addSteam();
        Lab::addHeroic();
        QVERIFY(Lab::addLutris());
        Lab::addMenu();
        QDir().mkpath(places.groups);
        for (const QString &path : {reaperPath(), places.wrappers[0]}) {
            QDir().mkpath(QFileInfo(path).path());
            QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), path));
        }
        Lab::write(places.logs[0], "started\n");
        const QMutexLocker lock(&around->mutex);
        around->others = false;
        around->said.clear();
        around->notices.clear(); // of a service that was ended in a test, but whose program goes on
        around->screens.clear();
    }

    void aGameOfSteam()
    {
        Keeper keeper(places);
        keeper.grace = 200;
        QVERIFY(keeper.claim());
        keeper.start();
        QVERIFY(keeper.Choose(u"hold"_s, true));
        QVERIFY(running(keeper).isEmpty());
        QTRY_COMPARE(around->held(false), 0);
        const auto game = steamGame(1001, 1500);
        QTRY_COMPARE_WITH_TIMEOUT(running(keeper), QStringList{u"steam:1001"_s}, 1000);
        QCOMPARE(keeper.Start(u"steam:1001"_s, {}), u"running"_s);
        QTRY_VERIFY(state(keeper)[u"holding"_s].toBool());
        QCOMPARE(around->held(false), 1);
        QTRY_COMPARE(around->held(true), 1);
        const QStringList said = around->take();
        QVERIFY(said.contains(u"RegisterGameByPID"_s));
        QCOMPARE(state(keeper)[u"running"_s][0][u"name"_s].toString(), u"Paper Harbour"_s);
        QTRY_VERIFY_WITH_TIMEOUT(running(keeper).isEmpty(), 4000);
        QTRY_COMPARE(around->held(false), 0);
        QTRY_COMPARE(around->held(true), 0);
        QVERIFY(around->take().contains(u"UnregisterGameByPID"_s));
        const auto total = Times::read().totals[u"steam:1001"_s];
        QCOMPARE(total.sessions, 1);
        QVERIFY2(total.seconds == 1, qPrintable(QString::number(total.seconds)));
        QCOMPARE(total.name, u"Paper Harbour"_s);
        QVERIFY(!(QFile::permissions(Times::path()) & (QFile::ReadGroup | QFile::ReadOther)));
        QCOMPARE(state(keeper)[u"recent"_s][0][u"key"_s].toString(), u"steam:1001"_s);
    }

    void onlyWhatIsAGame()
    {
        Keeper keeper(places);
        keeper.start();
        const auto script = steamGame(1001, 700, {u"iscriptevaluator.exe"_s}); // installs what the game needs
        const auto unknown = steamGame(999, 700);
        const auto zero = steamGame(0, 700);
        QTest::qWait(600);
        QVERIFY(running(keeper).isEmpty());
        QCOMPARE(around->held(true), 0);
    }

    void aLauncherInALauncher()
    {
        Keeper keeper(places);
        keeper.grace = 400;
        keeper.start();
        group(u"app-org.example.tiles@a1.service"_s, true);
        QTRY_COMPARE(running(keeper), QStringList{u"desktop:org.example.tiles"_s});
        group(u"app-org.example.tiles-77.scope"_s, true); // it starts itself again in another one
        group(u"app-org.example.tiles@a1.service"_s, false);
        QTest::qWait(500);
        QCOMPARE(running(keeper).size(), 1);
        group(u"app-org.example.tiles-77.scope"_s, false);
        QTest::qWait(150);
        group(u"app-org.example.tiles@b2.service"_s, true); // and again, after a moment without any
        QTRY_COMPARE(running(keeper).size(), 1);
        QDir(places.groups + u"/app-org.example.tiles@b2.service"_s).removeRecursively();
        QTRY_VERIFY(running(keeper).isEmpty());
        QTRY_COMPARE(Times::read().totals[u"desktop:org.example.tiles"_s].sessions, 1);
        group(u"app-org.example.text@c3.service"_s, true); // not a game
        group(u"app-org.kde.dolphin-5.scope"_s, true);
        QTest::qWait(200);
        QVERIFY(running(keeper).isEmpty());
    }

    void lutrisAndHeroic()
    {
        Keeper keeper(places);
        keeper.grace = 100;
        keeper.start();
        const auto moss = play(places.wrappers[0], {u"900"_s});
        // the process calls itself "lutris-wrapper: Moss Signal", see main()
        QTRY_COMPARE_WITH_TIMEOUT(running(keeper), QStringList{u"lutris:5"_s}, 2000);
        QTRY_VERIFY_WITH_TIMEOUT(running(keeper).isEmpty(), 3000);

        const auto comet = play(QCoreApplication::applicationFilePath(), {u"--sleep"_s, u"1500"_s}, {u"HEROIC_APP_NAME=Comet1"_s, u"HEROIC_APP_RUNNER=legendary"_s});
        QFile log(places.logs[0]);
        QVERIFY(log.open(QIODevice::Append));
        log.write("Launching\n");
        log.close();
        QTRY_COMPARE_WITH_TIMEOUT(running(keeper), QStringList{u"heroic:legendary:Comet1"_s}, 2000);
        const auto second = play(QCoreApplication::applicationFilePath(), {u"--sleep"_s, u"2200"_s}, {u"HEROIC_APP_NAME=Comet1"_s, u"HEROIC_APP_RUNNER=legendary"_s});
        comet->waitForFinished();
        QTest::qWait(400);
        QCOMPARE(running(keeper).size(), 1); // another one of the family goes on
        QTRY_VERIFY_WITH_TIMEOUT(running(keeper).isEmpty(), 4000);
        QTRY_COMPARE(Times::read().totals[u"heroic:legendary:Comet1"_s].sessions, 1);
    }

    void steamIsUpdated()
    {
        Spotter spotter(places);
        QSignalSpy began(&spotter, &Spotter::began);
        spotter.start();
        QVERIFY(QFile::rename(reaperPath(), reaperPath() + u".old"_s));
        QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), reaperPath()));
        QTest::qWait(900);
        const auto game = steamGame(1001, 300);
        QTRY_VERIFY(!began.isEmpty());
    }

    void theServiceEndsInTheMiddle()
    {
        qint64 from = 0;
        const auto game = steamGame(1001, 4000);
        {
            Keeper keeper(places);
            keeper.start();
            QCOMPARE(running(keeper).size(), 1); // it ran before the service
            from = Times::read().now.value(0).from;
            QVERIFY(from > 0);
        }
        // The time of the service that ended is on the disk, as after a crash. While it was away the game went on.
        QTest::qWait(1200);
        {
            Keeper keeper(places);
            keeper.start();
            QCOMPARE(Times::read().now.value(0).from, from);
            QCOMPARE(Times::read().totals.size(), 0);
        }
        // Now the game ends meanwhile: what is known until then counts, once
        Times times = Times::read();
        times.now[0].from -= 100'000;
        QVERIFY(times.write());
        QProcess *process = game.get();
        process->waitForFinished();
        {
            Keeper keeper(places);
            keeper.start();
            const auto total = Times::read().totals[u"steam:1001"_s];
            QCOMPARE(total.sessions, 1);
            QVERIFY2(total.seconds >= 100 && total.seconds <= 102, qPrintable(QString::number(total.seconds)));
            QVERIFY(Times::read().now.isEmpty());
        }
        // The computer was started anew: that clock says nothing any more
        times.boot = u"another"_s;
        times.totals.clear();
        QVERIFY(times.write());
        {
            Keeper keeper(places);
            keeper.start();
            QVERIFY(Times::read().totals[u"steam:1001"_s].seconds >= 100 && Times::read().totals[u"steam:1001"_s].seconds <= 102);
        }
        // and a process that has the number and the moment of the old one is another one
        const auto other = steamGame(1001, 1500);
        {
            Keeper keeper(places);
            keeper.start();
            QCOMPARE(running(keeper).size(), 1);
        }
        times = Times::read();
        times.now[0].from -= 100'000;
        times.boot = u"another"_s;
        QVERIFY(times.write());
        {
            Keeper keeper(places);
            keeper.start();
            QVERIFY(Times::read().now.value(0).from > times.now[0].from + 50'000);
        }
    }

    void aBrokenFileOfTimes()
    {
        Lab::write(Times::path(), "{\"totals\":{\"steam:1\":");
        Keeper keeper(places);
        keeper.start();
        QVERIFY(!Times::read().broken);
        const QStringList kept = QDir(Shelf::folder()).entryList({u"time.json.broken-*"_s});
        QCOMPARE(kept.size(), 1);
        QVERIFY(!Files::read(Shelf::folder() + u'/' + kept[0]).isEmpty());
    }

    void quiet()
    {
        around->others = true;
        Keeper keeper(places);
        keeper.grace = 100;
        keeper.start();
        const auto game = steamGame(1001, 3500);
        QTRY_COMPARE(running(keeper).size(), 1);
        QTest::qWait(200);
        QCOMPARE(around->held(false), 0); // nobody has chosen it
        QCOMPARE(around->held(true), 0); // the game sees to it
        around->others = false;
        bus().send(QDBusMessage::createSignal(u"/org/kde/Solid/PowerManagement/PolicyAgent"_s, u"org.kde.Solid.PowerManagement.PolicyAgent"_s, u"InhibitionsChanged"_s) << QStringList() << QStringList());
        QTRY_COMPARE(around->held(true), 1); // not any more
        // on, off and on while it runs
        QVERIFY(keeper.Choose(u"hold"_s, true));
        QTRY_COMPARE(around->held(false), 1);
        QVERIFY(keeper.Choose(u"hold"_s, false));
        QTRY_COMPARE(around->held(false), 0);
        QVERIFY(keeper.Choose(u"hold"_s, true));
        QVERIFY(keeper.Choose(u"hold"_s, false)); // before there was an answer
        QTest::qWait(200);
        QCOMPARE(around->held(false), 0);
        QVERIFY(keeper.Choose(u"hold"_s, true));
        QTRY_COMPARE(around->held(false), 1);
        // the person lets them through in Plasma
        QMetaObject::invokeMethod(around, [this] {
            const QMutexLocker lock(&around->mutex);
            around->notices.clear();
            around->tell(bus());
        }, Qt::BlockingQueuedConnection);
        QTRY_VERIFY(state(keeper)[u"revoked"_s].toBool());
        QVERIFY(keeper.Choose(u"awake"_s, true));
        QTest::qWait(200);
        QCOMPARE(around->held(false), 0);
        // Plasma starts anew: it knows of nothing, and is asked again
        QVERIFY(keeper.Choose(u"hold"_s, false));
        QVERIFY(keeper.Choose(u"hold"_s, true));
        QTRY_COMPARE(around->held(false), 1);
        QMetaObject::invokeMethod(around, [this] {
            bus().unregisterService(u"org.freedesktop.Notifications"_s);
            around->notices.clear();
            bus().registerService(u"org.freedesktop.Notifications"_s);
        }, Qt::BlockingQueuedConnection);
        QTRY_COMPARE(around->held(false), 1);
        QTRY_VERIFY_WITH_TIMEOUT(running(keeper).isEmpty(), 5000);
        QTRY_COMPARE(around->held(false), 0);
        QTRY_COMPARE(around->held(true), 0);
        QVERIFY(!around->take().contains(u"WRONG NUMBER"_s));
        QVERIFY(!keeper.Choose(u"other"_s, true));
        QVERIFY(Times::read().hold);
    }

    void starting()
    {
        QVERIFY(Shelf::change([](Shelf &shelf) { shelf.own << Shelf::Own{u"a1"_s, u"Kite"_s, Lab::bin + u"/tiles"_s, u"$HOME %h ;ls"_s, {}}; }));
        Keeper keeper(places);
        keeper.start();
        around->take();
        QCOMPARE(keeper.Start(u"steam:1001"_s, u"token"_s), QString());
        QStringList said = around->take();
        QCOMPARE(said.size(), 1);
        QStringList words = said[0].split(u'|');
        QVERIFY2(words[0].startsWith(u"app-steam@"_s) && words[0].endsWith(u".service"_s), qPrintable(words[0]));
        for (const QString &wanted : {u"Type=exec"_s, u"ExitType=cgroup"_s, u"Slice=app.slice"_s, u"no-env-expand"_s, u"steam://rungameid/1001"_s, u"Environment=XDG_ACTIVATION_TOKEN=token,DESKTOP_STARTUP_ID=token"_s, Lab::bin + u"/steam"_s})
            QVERIFY2(words.contains(wanted), qPrintable(wanted));
        QCOMPARE(state(keeper)[u"starting"_s][0][u"key"_s].toString(), u"steam:1001"_s);
        QCOMPARE(keeper.Start(u"steam:1001"_s, {}), QString()); // a second click
        QVERIFY(around->take().isEmpty());
        QCOMPARE(keeper.Start(u"own:a1"_s, {}), QString());
        words = around->take()[0].split(u'|');
        QVERIFY(words[0].startsWith(u"app-io.github.jvwaldrich0.VitroGames.own.a1@"_s));
        QVERIFY(words.contains(u"$HOME"_s) && words.contains(u"%h"_s) && words.contains(u";ls"_s));
        for (const QString &key : {u"steam:4242"_s, u"steam:1001; rm"_s, QString(), u"../x"_s})
            QCOMPARE(keeper.Start(key, {}), u"unknown"_s);
        QCOMPARE(keeper.Start(u"heroic:gog:2002"_s, {}), u"away"_s);
        QFile::remove(Lab::bin + u"/lutris"_s);
        QDir().mkpath(Lab::home + u"/Games/moss"_s);
        QVERIFY(Lab::sql(Lab::lutris() + u"/pga.db"_s, "UPDATE games SET directory = NULL WHERE id = 5"));
        QCOMPARE(keeper.Start(u"lutris:5"_s, {}), u"launcher"_s);
        Lab::program(u"lutris"_s);
        QCOMPARE(keeper.Ask(u"steam:1001"_s, u"start"_s, {}), u"unknown"_s);
        QVERIFY(around->take().isEmpty());
        QCOMPARE(keeper.Ask(u"steam:1001"_s, u"uninstall"_s, {}), QString());
        QVERIFY(around->take()[0].contains(u"steam://uninstall/1001"_s));
        QVERIFY(!QFile::exists(Lab::log));
    }

    void hiddenOnesHaveNoName()
    {
        QVERIFY(Shelf::change([](Shelf &shelf) { shelf.marks[u"steam:1001"_s].hidden = true; }));
        Keeper keeper(places);
        keeper.start();
        QVERIFY(!keeper.State().contains(u"1001"_s));
        const auto game = steamGame(1001, 400);
        QTRY_COMPARE(running(keeper).size(), 1);
        QVERIFY(!keeper.State().contains(u"Harbour"_s));
    }
};

int main(int argc, char **argv)
{
    if (QByteArray(argv[0]).endsWith("/reaper"))
        return reaper(argc, argv);
    if (QByteArray(argv[0]).endsWith("/lutris-wrapper")) { // it gives itself a title, over the words that it was started with
        const int ms = atoi(argv[1]);
        char *const end = argv[argc - 1] + strlen(argv[argc - 1]);
        memset(argv[0], 0, size_t(end - argv[0]));
        prctl(PR_SET_MM, PR_SET_MM_ARG_START, 0, 0, 0);
        strncpy(argv[0], "lutris-wrapper: Moss Signal", size_t(end - argv[0]));
        return usleep(useconds_t(ms) * 1000);
    }
    if (argc > 2 && !strcmp(argv[1], "--sleep"))
        return usleep(useconds_t(atoi(argv[2])) * 1000);
    QCoreApplication app(argc, argv);
    TestService test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_service.moc"
