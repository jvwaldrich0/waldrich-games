// SPDX-License-Identifier: GPL-3.0-or-later
// The real window over an invented library: what it shows, and what a click asks of whom.
#include "decoder.h"
#include "desk.h"
#include "lab.h"
#include "pad.h"

#include <QApplication>
#include <QDBusConnection>
#include <QJsonArray>
#include <QJsonDocument>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <linux/input-event-codes.h>

namespace
{
QStringList warnings;
void hear(QtMsgType type, const QMessageLogContext &, const QString &text)
{
    if (type == QtFatalMsg)
        fprintf(stderr, "%s\n%s\n", qPrintable(warnings.join(u'\n')), qPrintable(text));
    if (type >= QtWarningMsg && !text.contains("portal"_L1) && !text.contains("propagateSizeHints"_L1) && !text.contains("locale"_L1) && !text.contains("platform plugin"_L1) && !text.contains("raise()"_L1) && !text.contains("requestActivate"_L1))
        warnings << text;
}

struct Glass { // the window, and somebody in front of it
    std::unique_ptr<Desk> desk = std::make_unique<Desk>();
    std::unique_ptr<QQmlApplicationEngine> engine = std::make_unique<QQmlApplicationEngine>();
    QQuickWindow *window = nullptr;

    Glass()
    {
        engine->setInitialProperties({{u"desk"_s, QVariant::fromValue(desk.get())}});
        engine->loadFromModule("VitroGames", "Main");
        window = qobject_cast<QQuickWindow *>(engine->rootObjects().value(0));
        if (!window || !QTest::qWaitForWindowExposed(window))
            qFatal("no window");
        window->requestActivate();
        if (!QTest::qWaitFor([&] { return !desk->reading(); }, 10'000))
            qFatal("it reads forever");
        QTest::qWait(100);
    }
    ~Glass()
    {
        engine.reset();
        desk.reset();
    }
    template<typename Match> static QQuickItem *find(QQuickItem *in, const Match &match)
    {
        if (!in->isVisible())
            return nullptr;
        if (match(in))
            return in;
        const auto children = in->childItems();
        for (QQuickItem *child : children)
            if (QQuickItem *found = find(child, match))
                return found;
        return nullptr;
    }
    template<typename Match> QQuickItem *find(const Match &match) const { return find(window->contentItem(), match); }
    QQuickItem *button(const QString &text) const
    {
        QQuickItem *last = nullptr; // what is on top
        find([&](QQuickItem *item) {
            const QMetaObject *meta = item->metaObject();
            const bool clicks = meta->indexOfSignal("clicked()") >= 0 || meta->indexOfSignal("toggled(bool)") >= 0 || meta->indexOfSignal("chosen()") >= 0 || item->property("chosen").isValid() || meta->indexOfMethod("choose()") >= 0;
            if (item->isEnabled() && clicks && (item->property("text").toString() == text || item->property("label").toString() == text || item->property("name").toString() == text || item->property("modelData").toMap().value(u"name"_s) == text))
                last = item;
            return false;
        });
        return last;
    }
    void hit(const QQuickItem *item) const { QTest::mouseClick(window, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint()); }
    bool click(const QString &text, int most = 3000) const
    {
        QQuickItem *item = nullptr;
        if (!QTest::qWaitFor([&] { return (item = button(text)); }, most))
            return false;
        QTest::qWait(350); // until it stands still
        if ((item = button(text)))
            hit(item);
        return item;
    }
    bool says(const QString &text, int most = 5000) const
    {
        return QTest::qWaitFor([&] { return find([&](QQuickItem *item) { return item->property("text").toString().contains(text); }) != nullptr; }, most);
    }
    // Nothing that a stranger wrote is read as a page: that could load a picture from anywhere
    QString rich() const
    {
        const auto *item = find([&](QQuickItem *item) { return item->property("textFormat").isValid() && item->property("textFormat").toInt() != Qt::PlainText && item->inherits("QQuickText"); });
        return item ? item->property("text").toString() + u'!' : QString();
    }
    void key(Qt::Key key, Qt::KeyboardModifiers with = {}) const
    {
        QTest::keyClick(window, key, with);
        QTest::qWait(50);
    }
    void type(const QString &text) const
    {
        for (const QChar c : text)
            QTest::keyClick(window, c.toLatin1());
        QTest::qWait(50);
    }
    void call(const char *name, const QVariant &word) const { QMetaObject::invokeMethod(window, name, word); }
    bool asking() const { return window->property("sheetOpen").toBool(); }
    QString chosen() const { return window->property("chosen").toString(); }
    QStringList keys() const
    {
        QStringList out;
        for (int i = 0; i < desk->shown()->count(); ++i)
            out << desk->shown()->key(i);
        return out;
    }
};

// The service, that only writes down what it is asked
class Service : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroGames")

public:
    QStringList asked;
    QString answer;
    QJsonObject state{{u"hold"_s, false}, {u"awake"_s, true}};
    void tell(const QString &running = {})
    {
        state[u"running"_s] = running.isEmpty() ? QJsonArray() : QJsonArray{QJsonObject{{u"key"_s, running}, {u"name"_s, u"Paper Harbour"_s}, {u"from"_s, Times::clock() - 125 * 60'000}}};
        Q_EMIT Changed();
    }

public Q_SLOTS:
    Q_SCRIPTABLE QString State() { return QString::fromUtf8(QJsonDocument(state).toJson()); }
    Q_SCRIPTABLE QString Start(const QString &key, const QString &) { asked << u"start "_s + key; return answer; }
    Q_SCRIPTABLE QString Ask(const QString &key, const QString &what, const QString &) { asked << what + u' ' + key; return answer; }
    Q_SCRIPTABLE bool Choose(const QString &name, bool on)
    {
        asked << name + (on ? u" on"_s : u" off"_s);
        state[name] = on;
        Q_EMIT Changed();
        return true;
    }

Q_SIGNALS:
    Q_SCRIPTABLE void Changed();
};
}

class TestWindow : public QObject
{
    Q_OBJECT
    Service *service = nullptr;

private Q_SLOTS:
    void initTestCase()
    {
        QVERIFY(Lab::home == QDir::homePath());
        qInstallMessageHandler(hear);
    }
    void init()
    {
        Lab::clean();
        Lab::addSteam();
        Lab::addHeroic();
        QVERIFY(Lab::addLutris());
        Lab::addBottles();
        Lab::addMenu();
        service = new Service;
        auto bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, u"service"_s);
        QVERIFY(bus.registerObject(u"/Games"_s, service, QDBusConnection::ExportScriptableContents));
        QVERIFY(bus.registerService(QStringLiteral(APP_ID)));
        warnings.clear();
    }
    void cleanup()
    {
        QDBusConnection::disconnectFromBus(u"service"_s);
        delete service;
        QCOMPARE(warnings, QStringList());
        QVERIFY(!QFile::exists(Lab::log)); // the window starts nothing by itself
    }

    void lists()
    {
        Glass glass;
        QTRY_COMPARE(glass.desk->shown()->count(), 12);
        QVERIFY(glass.says(u"Paper Harbour"_s));
        glass.desk->choose(u"order"_s, u"name"_s);
        QStringList names;
        for (const QString &key : glass.keys())
            names << glass.desk->item(key)[u"name"_s].toString();
        QCOMPARE(names.size(), 12);
        QVERIFY(names.indexOf(u"Comet Post"_s) < names.indexOf(u"Fern and Iron"_s) && names.indexOf(u"Fern and Iron"_s) < names.indexOf(u"Kite Valley"_s));
        glass.desk->choose(u"order"_s, u"time"_s);
        QCOMPARE(glass.desk->item(glass.keys()[0])[u"played"_s].toLongLong(), 5400);
        glass.desk->choose(u"order"_s, u"last"_s);
        QCOMPARE(glass.keys().first(), u"heroic:legendary:Comet1"_s);
        glass.call("go", u"steam"_s);
        QCOMPARE(glass.desk->shown()->count(), 3);
        glass.call("go", u"recent"_s);
        QVERIFY(glass.desk->shown()->count() >= 4 && glass.desk->shown()->count() < 12);
        glass.call("go", u"favourites"_s);
        QVERIFY(glass.says(QGuiApplication::translate("Main", "No favourites yet")));
        QCOMPARE(glass.rich(), QString());
    }

    void searching()
    {
        Lab::write(Lab::menu() + u"/z.desktop"_s, Lab::entry("Épée Noire", "tiles"));
        Glass glass;
        QTRY_COMPARE(glass.desk->shown()->count(), 13);
        glass.type(u"epee"_s); // typing anywhere searches, and marks on letters don't matter
        QTRY_COMPARE(glass.desk->shown()->count(), 1);
        glass.key(Qt::Key_Down);
        glass.key(Qt::Key_Return);
        QCOMPARE(glass.chosen(), u"desktop:z"_s);
        glass.key(Qt::Key_Escape);
        QCOMPARE(glass.chosen(), QString());
        glass.key(Qt::Key_Escape);
        QTRY_COMPARE(glass.desk->shown()->count(), 13);
    }

    void playing()
    {
        Glass glass;
        QTRY_VERIFY(glass.desk->now().contains(u"hold"_s));
        glass.call("reveal", u"steam:1001"_s);
        QVERIFY(glass.says(u"9.0-4"_s));
        QTest::qWait(300);
        glass.key(Qt::Key_Return); // the button to play has the keyboard
        QTRY_COMPARE(service->asked, QStringList{u"start steam:1001"_s});
        service->tell(u"steam:1001"_s);
        QTRY_COMPARE(glass.window->visibility(), QWindow::Minimized);
        QTRY_VERIFY(!glass.desk->property("awake").toBool());
        // while it is away nothing is read, however much its launcher writes
        const int stamp = glass.desk->stamp();
        Lab::write(Lab::steam() + u"/steamapps/appmanifest_1003.acf"_s, Lab::manifest(1003, "New one", "New", 5));
        QTest::qWait(2500);
        QCOMPARE(glass.desk->stamp(), stamp);
        service->tell();
        QTRY_VERIFY(glass.window->visibility() == QWindow::Windowed);
        QTRY_COMPARE(glass.desk->shown()->count(), 13); // and then it is
        // a game that was started elsewhere doesn't take the window away
        service->tell(u"steam:1002"_s);
        QVERIFY(glass.says(u"2 h 5 min"_s));
        QCOMPARE(glass.window->visibility(), QWindow::Windowed);
        service->tell();
        QTRY_VERIFY(!glass.desk->playing());
        // close it instead
        glass.desk->choose(u"away"_s, u"close"_s);
        glass.key(Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE(service->asked.size(), 2);
        service->tell(u"steam:1001"_s);
        QTRY_VERIFY(!glass.window->isVisible());
    }

    void whatIsInTheWay()
    {
        Glass glass;
        service->answer = u"away"_s;
        glass.desk->play(u"steam:1002"_s);
        QVERIFY(glass.says(QGuiApplication::translate("Main", "The disk of this game isn't there.")));
        QDBusConnection(u"service"_s).unregisterService(QStringLiteral(APP_ID));
        glass.desk->play(u"steam:1002"_s);
        QVERIFY(glass.says(QGuiApplication::translate("Main", "The service of Vitro Games doesn't answer, so nothing can be started.")));
    }

    void uninstalling()
    {
        Glass glass;
        glass.call("reveal", u"steam:1001"_s);
        const QString word = QGuiApplication::translate("Details", "Uninstall…");
        QVERIFY(glass.click(word));
        QTRY_VERIFY(glass.asking());
        glass.key(Qt::Key_Return); // Enter alone isn't a yes
        QTRY_VERIFY(!glass.asking());
        QVERIFY(service->asked.isEmpty());
        QVERIFY(glass.click(word));
        QVERIFY(glass.click(QGuiApplication::translate("Main", "Ask Steam to uninstall it")));
        QTRY_COMPARE(service->asked, QStringList{u"uninstall steam:1001"_s});
        QVERIFY(QFile::exists(Lab::steam() + u"/steamapps/common/Paper Harbour/game"_s));
    }

    void favouritesAndHidden()
    {
        {
            Glass glass;
            QTRY_COMPARE(glass.desk->shown()->count(), 12);
            glass.key(Qt::Key_D, Qt::ControlModifier);
            const QString first = glass.keys()[0];
            QTRY_COMPARE(glass.desk->counts()[u"favourites"_s].toInt(), 1);
            QVERIFY(glass.desk->item(first)[u"favourite"_s].toBool());
            glass.key(Qt::Key_H, Qt::ControlModifier);
            QTRY_COMPARE(glass.desk->shown()->count(), 11);
            QVERIFY(!glass.keys().contains(first));
        }
        Glass glass; // it is kept
        QCOMPARE(glass.desk->counts()[u"hidden"_s].toInt(), 1);
        glass.call("go", u"hidden"_s);
        QCOMPARE(glass.desk->shown()->count(), 1);
        glass.desk->hide(glass.keys()[0], false);
        QCOMPARE(glass.desk->counts()[u"all"_s].toInt(), 12);
    }

    void addingOne()
    {
        Lab::program(u"kite"_s);
        const QString program = Lab::bin + u"/kite"_s;
        Glass glass;
        QTRY_COMPARE(glass.desk->shown()->count(), 12);
        const auto put = [&](const QString &name, const QString &program, const QString &arguments = {}, const QString &folder = {}) { return glass.desk->put({{u"name"_s, name}, {u"program"_s, program}, {u"arguments"_s, arguments}, {u"folder"_s, folder}}); };
        QCOMPARE(put({}, program), u"name"_s);
        QCOMPARE(put(u"x"_s, u"kite"_s), u"program"_s);
        QCOMPARE(put(u"x"_s, Lab::home), u"program"_s);
        QCOMPARE(put(u"x"_s, program, u"\"open"_s), u"arguments"_s);
        QCOMPARE(put(u"x"_s, program, {}, u"/nowhere"_s), u"folder"_s);
        Lab::write(Lab::home + u"/setup.exe"_s, "MZ");
        QCOMPARE(put(u"x"_s, Lab::home + u"/setup.exe"_s), u"wine"_s);
        glass.key(Qt::Key_N, Qt::ControlModifier);
        QTRY_VERIFY(glass.asking());
        QTest::qWait(300);
        glass.type(u"My kite"_s);
        glass.key(Qt::Key_Tab);
        glass.type(program);
        glass.key(Qt::Key_Return);
        QTRY_VERIFY(!glass.asking());
        QCOMPARE(Shelf::read().own.size(), 1);
        QTRY_COMPARE(glass.desk->shown()->count(), 13);
        glass.call("go", u"own"_s);
        const QString key = glass.keys().value(0);
        QVERIFY(key.startsWith(u"own:"_s));
        // a cover for it, made again from its points
        QImage(30, 40, QImage::Format_RGB32).save(Lab::home + u"/c.png"_s);
        glass.desk->setCover(key, QUrl::fromLocalFile(Lab::home + u"/c.png"_s));
        const QString cover = glass.desk->chosenCover(key);
        QCOMPARE(QImage(cover).size(), QSize(600, 900));
        Lab::write(Lab::home + u"/bad.png"_s, "\x89PNG\r\n and nothing more");
        glass.desk->setCover(key, QUrl::fromLocalFile(Lab::home + u"/bad.png"_s));
        QCOMPARE(glass.desk->chosenCover(key), cover);
        glass.desk->drop(key);
        QTRY_COMPARE(glass.desk->counts()[u"all"_s].toInt(), 12);
        QVERIFY(!QFile::exists(cover));
        QVERIFY(QFile::exists(program)); // only the entry is gone
    }

    void strangers()
    {
        Lab::write(Lab::steam() + u"/steamapps/appmanifest_1008.acf"_s, Lab::manifest(1008, "<img src='http://192.0.2.1/x'><b>Nasty</b>\\n\\n&amp;", "../../x", 5));
        Glass glass;
        QTRY_COMPARE(glass.desk->shown()->count(), 13);
        glass.call("reveal", u"steam:1008"_s);
        QVERIFY(glass.says(u"<img src="_s));
        QCOMPARE(glass.rich(), QString());
        QCOMPARE(glass.desk->about(u"steam:1008"_s)[u"folder"_s].toString(), QString());
        glass.call("uninstall", glass.desk->about(u"steam:1008"_s));
        QTRY_VERIFY(glass.asking());
        QCOMPARE(glass.rich(), QString());
    }

    void sizes()
    {
        Lab::write(Lab::steam() + u"/steamapps/compatdata/1001/pfx/save"_s, QByteArray(1 << 20, 'x'));
        QVERIFY(QFile::link(u"/usr"_s, Lab::steam() + u"/steamapps/compatdata/1001/pfx/z:"_s)); // as Wine makes it
        Desk desk;
        QTRY_VERIFY(!desk.reading());
        QSignalSpy spy(&desk, &Desk::measured);
        desk.measure(u"steam:1001"_s);
        QTRY_COMPARE(spy.size(), 1);
        const QVariantMap sizes = spy[0][1].toMap();
        QCOMPARE(sizes[u"folder"_s].toLongLong(), 5000);
        QVERIFY(sizes[u"prefix"_s].toLongLong() >= 1 << 20 && sizes[u"prefix"_s].toLongLong() < 3 << 20);
    }

    void controller()
    {
        Glass glass;
        QTRY_COMPARE(glass.desk->shown()->count(), 12);
        auto *pad = glass.window->findChild<Pad *>();
        QVERIFY(pad);
        QTRY_VERIFY(pad->on());
        QTRY_VERIFY(glass.window->activeFocusItem());
        const auto press = [&](int button) { pad->event(EV_KEY, button, 1); pad->event(EV_KEY, button, 0); QTest::qWait(60); };
        press(BTN_DPAD_RIGHT);
        press(BTN_SOUTH);
        QCOMPARE(glass.chosen(), glass.keys()[1]);
        QTest::qWait(300);
        press(BTN_EAST);
        QCOMPARE(glass.chosen(), QString());
        press(BTN_START);
        QTRY_COMPARE(service->asked, QStringList{u"start "_s + glass.keys()[1]});
        press(BTN_TR);
        QCOMPARE(glass.desk->view(), u"recent"_s);
        press(BTN_TL);
        QCOMPARE(glass.desk->view(), u"all"_s);
        press(BTN_NORTH);
        QTRY_COMPARE(glass.desk->counts()[u"favourites"_s].toInt(), 1);
        // a stick that is held goes on, and one that trembles in the middle does nothing

        auto *sight = qvariant_cast<QQuickItem *>(glass.window->property("sight"));
        sight->setProperty("currentIndex", 0);
        pad->event(EV_ABS, ABS_X, 900);
        pad->event(EV_ABS, ABS_X, -4000);
        QCOMPARE(sight->property("currentIndex").toInt(), 0);
        pad->event(EV_ABS, ABS_X, 32000);
        QTRY_VERIFY(sight->property("currentIndex").toInt() >= 3);
        pad->event(EV_ABS, ABS_X, 0);
        const int now = sight->property("currentIndex").toInt();
        QTest::qWait(400);
        QCOMPARE(sight->property("currentIndex").toInt(), now);
        glass.desk->choose(u"pad"_s, false);
        QVERIFY(!pad->on());
    }

    void theQuiet()
    {
        Glass glass;
        QVERIFY(glass.click(QGuiApplication::translate("Side", "Hold notices")));
        QTRY_COMPARE(service->asked, QStringList{u"hold on"_s});
        QTRY_VERIFY(glass.desk->now()[u"hold"_s].toBool());
    }

    void narrow()
    {
        Glass glass;
        glass.window->resize(400, 640);
        QTest::qWait(300);
        glass.call("reveal", u"lutris:5"_s);
        QTest::qWait(300);
        QVERIFY(glass.says(u"Moss Signal"_s));
        // nothing stands out of the window
        const auto *wide = glass.find([&](QQuickItem *item) { return item->inherits("QQuickText") && !item->property("text").toString().isEmpty() && item->mapToScene(QPointF(item->width(), 0)).x() > 401; });
        QVERIFY2(!wide, wide ? qPrintable(wide->property("text").toString()) : "");
    }
};

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--decoder"))
        return Decoder::main();
    if (!Lab::make())
        return 1;
    Pad::folder = Lab::home + u"/no-input"_s; // the controllers of this computer aren't listened to
    QApplication app(argc, argv);
    TestWindow test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_window.moc"
