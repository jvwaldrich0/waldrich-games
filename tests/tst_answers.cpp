// SPDX-License-Identifier: GPL-3.0-or-later
// The search of the desktop finds the games of an invented home: the real service, started by a bus of its own.
#include "answers.h"
#include "lab.h"

#include <KRunner/ResultsModel>
#include <KRunner/RunnerManager>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDBusVirtualObject>
#include <QGuiApplication>
#include <QProcess>
#include <signal.h>

using namespace Qt::StringLiterals;

static const QString App = u"lu.waldrich.Games"_s, Krunner = u"org.kde.krunner1"_s;

static QDBusMessage ask(const QString &path, const QString &interface, const QString &method, const QVariantList &arguments)
{
    auto message = QDBusMessage::createMethodCall(App, path, interface, method);
    message.setArguments(arguments);
    return QDBusConnection::sessionBus().call(message);
}
static auto match(const QString &query) { return QDBusReply<QList<RemoteMatch>>(ask(u"/runner"_s, Krunner, u"Match"_s, {query})).value(); }
static void run(const QString &id, const QString &action = {}) { ask(u"/runner"_s, Krunner, u"Run"_s, {id, action}); }
static auto recent(int limit) { return QDBusReply<QList<RemoteRecent>>(ask(u"/runner"_s, u"lu.waldrich.App1"_s, u"Recent"_s, {limit})).value(); }

// The window and systemd, as far as they are asked here: no game is started.
class Others : public QDBusVirtualObject
{
public:
    QStringList asked;
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &bus) override
    {
        asked << message.member() + u' ' + message.arguments().value(0).toString();
        return message.member() == "StartTransientUnit"_L1 ? bus.send(message.createReply(QVariant::fromValue(QDBusObjectPath("/job/1")))) : true;
    }
};

class TestAnswers : public QObject
{
    Q_OBJECT
    Others m_others;

private Q_SLOTS:
    void initTestCase()
    {
        qDBusRegisterMetaType<RemoteMatch>();
        qDBusRegisterMetaType<QList<RemoteMatch>>();
        qDBusRegisterMetaType<RemoteRecent>();
        qDBusRegisterMetaType<QList<RemoteRecent>>();
        auto bus = QDBusConnection::sessionBus();
        QVERIFY(bus.registerVirtualObject(u"/Window"_s, &m_others) && bus.registerService(App + u".Window"_s));
        QVERIFY(bus.registerVirtualObject(u"/org/freedesktop/systemd1"_s, &m_others) && bus.registerService(u"org.freedesktop.systemd1"_s));
    }
    void krunner()
    {
        KRunner::ResultsModel model;
        model.runnerManager()->setAllowedRunners({App});
        const auto find = [&](const QString &query) {
            model.setQueryString(query);
            return QTest::qWaitFor([&] { return !model.querying(); }, 10'000);
        };
        QVERIFY(find(u"h"_s));
        QVERIFY(!QDBusConnection::sessionBus().interface()->isServiceRegistered(App)); // nothing runs before there is something to answer
        QVERIFY(find(u"harb"_s));
        QCOMPARE(model.rowCount(), 1);
        const auto best = model.getQueryMatch(model.index(0, 0));
        QCOMPARE(best.text(), u"Paper Harbour"_s);
        QCOMPARE(best.subtext(), u"Play"_s);
        QCOMPARE(best.matchCategory(), u"Games"_s);
        m_others.asked.clear();
        model.run(model.index(0, 0));
        QTRY_COMPARE(m_others.asked.size(), 1);
        QVERIFY(m_others.asked[0].startsWith(u"StartTransientUnit app-steam@"_s));
    }
    void lastPlayedFirst()
    {
        const auto all = recent(10);
        QVERIFY(all.size() >= 3);
        QCOMPARE(std::get<1>(all[0]), u"Comet Post"_s);
        QCOMPARE(std::get<1>(all[1]), u"Kite Valley"_s);
        QCOMPARE(std::get<4>(all[1]), 1700000500);
        for (int i = 1; i < all.size(); ++i)
            QVERIFY(std::get<4>(all[i - 1]) >= std::get<4>(all[i]) && std::get<4>(all[i]) > 0);
        QCOMPARE(recent(1).size(), 1);
        QVERIFY(match(u"er"_s).size() <= 5);
        QCOMPARE(match(u" h "_s).size(), 0);
    }
    void start()
    {
        m_others.asked.clear();
        run(u"steam:4242"_s);
        run(u"rubbish"_s);
        QTest::qWait(200);
        QVERIFY(m_others.asked.isEmpty());
        run(u"heroic:gog:2002"_s); // its disk isn't there: the window says it
        QTRY_COMPARE(m_others.asked, QStringList(u"Show heroic:gog:2002"_s));
        QVERIFY(!QFile::exists(Lab::log));
    }
    void hidden()
    {
        QVERIFY(Shelf::change([](Shelf &shelf) { shelf.marks[u"steam:1001"_s].hidden = true; }));
        QCOMPARE(match(u"harb"_s).size(), 0);
        for (const auto &one : recent(50))
            QVERIFY(std::get<0>(one) != u"steam:1001"_s);
    }
    void cleanupTestCase() { ::kill(QDBusConnection::sessionBus().interface()->servicePid(App), SIGTERM); }
};

int main(int argc, char *argv[])
{
    if (!qEnvironmentVariableIsSet("ANSWERS_HOME")) {
        const QString bus = QStandardPaths::findExecutable(u"dbus-run-session"_s), daemon = QStandardPaths::findExecutable(u"dbus-daemon"_s);
        if (bus.isEmpty() || !Lab::make()) // from here on no launcher that is installed is found
            qFatal("there is no place to test in");
        Lab::addSteam();
        Lab::addHeroic();
        for (const auto &[name, folder] : {std::pair(u"lu.waldrich.Games.service"_s, u"/dbus-1/services/"_s), {u"krunner/lu.waldrich.Games.desktop"_s, u"/krunner/dbusplugins/"_s}}) {
            QFile in(QStringLiteral(BUILD_DIR "/") + name);
            if (!in.open(QIODevice::ReadOnly))
                qFatal("%s isn't there", qPrintable(name));
            Lab::write(Lab::home + u"/.local/share"_s + folder + name.section(u'/', -1), in.readAll().replace(BIN_DIR "/", BUILD_DIR "/")); // the program that was just built
        }
        QDir(Lab::home).mkdir(u"run"_s, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
        qputenv("XDG_RUNTIME_DIR", QFile::encodeName(Lab::home) + "/run");
        qputenv("DBUS_SYSTEM_BUS_ADDRESS", "unix:path=/nonexistent");
        qputenv("QT_QPA_PLATFORM", "offscreen");
        qputenv("ANSWERS_HOME", "1");
        QStringList arguments{u"--dbus-daemon="_s + daemon, u"--"_s, QFileInfo(u"/proc/self/exe"_s).symLinkTarget()};
        for (int i = 1; i < argc; ++i)
            arguments << QString::fromLocal8Bit(argv[i]);
        return QProcess::execute(bus, arguments);
    }
    QGuiApplication app(argc, argv);
    TestAnswers test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_answers.moc"
