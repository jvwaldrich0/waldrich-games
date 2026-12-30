// SPDX-License-Identifier: GPL-3.0-or-later
#include "art.h"
#include "confine.h"
#include "decoder.h"
#include "lab.h"

#include <QGuiApplication>
#include <QPainter>
#include <QProcess>
#include <QRandomGenerator>
#include <QTcpServer>
#include <QTcpSocket>
#include <csignal>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

// A shop of games on this computer
class Shop : public QTcpServer
{
public:
    QList<QByteArray> asked;
    QByteArray answer;
    Shop()
    {
        connect(this, &QTcpServer::newConnection, this, [this] {
            QTcpSocket *socket = nextPendingConnection();
            connect(socket, &QTcpSocket::readyRead, this, [this, socket] {
                asked << socket->readAll();
                socket->write(answer);
                socket->disconnectFromHost();
            });
        });
        listen(QHostAddress::LocalHost);
    }
};

class TestCovers : public QObject
{
    Q_OBJECT

    static QByteArray picture(const char *format, const QSize &size, const QColor &color)
    {
        QImage image(size, QImage::Format_RGB32);
        image.fill(color);
        QByteArray out;
        QBuffer buffer(&out);
        buffer.open(QIODevice::WriteOnly);
        image.save(&buffer, format);
        return out;
    }
    static bool near(const QColor &a, const QColor &b) { return qAbs(a.red() - b.red()) < 12 && qAbs(a.green() - b.green()) < 12 && qAbs(a.blue() - b.blue()) < 12; }
    static Game steam(int id)
    {
        Game out;
        out.key = u"steam:"_s + QString::number(id);
        out.source = u"steam"_s;
        out.home = Lab::steam();
        out.name = u"x"_s;
        return out;
    }
    static QImage wait(Art &art, const Game &game, const QString &chosen = {})
    {
        QImage out;
        bool done = false;
        art.ask(game, chosen, QSize(60, 90), [&](const QImage &image) { out = image; done = true; });
        if (!QTest::qWaitFor([&] { return done; }, 10'000))
            qFatal("no answer about %s", qPrintable(game.key));
        return out;
    }

private Q_SLOTS:
    void initTestCase() { QVERIFY(Lab::make()); }
    void init() { Lab::clean(); }

    void formats()
    {
        Decoder decoder;
        const QString path = Lab::home + u"/a"_s;
        for (const char *format : {"png", "jpg", "webp"}) {
            const QByteArray bytes = picture(format, QSize(600, 900), Qt::darkCyan);
            if (bytes.isEmpty())
                continue; // this Qt can't write it
            Lab::write(path, bytes);
            const QImage image = decoder.read(path, QSize(200, 300));
            QCOMPARE(image.size(), QSize(200, 300));
            QVERIFY(near(image.pixelColor(100, 150), Qt::darkCyan));
        }
        for (const char *format : {"bmp", "ppm", "xpm"}) { // known to Qt, but no cover
            Lab::write(path, picture(format, QSize(60, 90), Qt::red));
            QVERIFY(decoder.read(path, QSize(60, 90)).isNull());
        }
        Lab::write(path, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"9\" height=\"9\"/>");
        QVERIFY(decoder.read(path, QSize(60, 90)).isNull());
        // a wide one fills the place, and what stands out is cut off
        QImage wide(300, 100, QImage::Format_RGB32);
        wide.fill(Qt::red);
        QPainter(&wide).fillRect(100, 0, 100, 100, Qt::green);
        QVERIFY(wide.save(path, "png"));
        QVERIFY(near(decoder.read(path, QSize(60, 90)).pixelColor(3, 45), Qt::green));
        QVERIFY(decoder.read(Lab::home + u"/none"_s, QSize(60, 90)).isNull());
        QVERIFY(decoder.read(path, QSize(60'000, 90)).isNull());
    }

    void broken()
    {
        Decoder decoder;
        const QString path = Lab::home + u"/a"_s;
        QRandomGenerator random(3);
        for (const char *format : {"png", "jpg", "webp"}) {
            const QByteArray whole = picture(format, QSize(64, 96), Qt::blue);
            for (int i = 0; i < 120 && !whole.isEmpty(); ++i) {
                QByteArray bytes = i % 3 ? whole : whole.first(random.bounded(int(whole.size())));
                for (int j = 0; j < i % 7 && !bytes.isEmpty(); ++j)
                    bytes[random.bounded(int(bytes.size()))] = char(random.bounded(256));
                Lab::write(path, bytes);
                const QImage image = decoder.read(path, QSize(20, 30));
                QVERIFY(image.isNull() || image.size() == QSize(20, 30));
            }
        }
        QByteArray huge = picture("png", QSize(4, 4), Qt::blue); // says that it is 60000 x 60000
        huge.replace(16, 8, QByteArray::fromHex("0000ea600000ea60"));
        Lab::write(path, huge);
        QVERIFY(decoder.read(path, QSize(20, 30)).isNull());
        QImage wide(10'000, 7000, QImage::Format_Mono); // a true one, small as a file, and more points than any cover
        wide.fill(0);
        QVERIFY(wide.save(path, "png"));
        QVERIFY(decoder.read(path, QSize(20, 30)).isNull());
        Lab::write(path, picture("png", QSize(40, 60), Qt::green));
        QVERIFY(!decoder.read(path, QSize(20, 30)).isNull());
    }

    void aHelperThatDies()
    {
        Decoder decoder;
        const QString path = Lab::home + u"/a"_s;
        Lab::write(path, picture("png", QSize(40, 60), Qt::green));
        QVERIFY(!decoder.read(path, QSize(20, 30)).isNull());
        const int pid = decoder.pid();
        kill(pid, SIGKILL);
        decoder.read(path, QSize(20, 30)); // this one may be lost
        QVERIFY(!decoder.read(path, QSize(20, 30)).isNull());
        QVERIFY(decoder.pid() != pid);
        // and one that hangs is ended
        decoder.patience = 300;
        const int hanging = decoder.pid();
        kill(hanging, SIGSTOP);
        QElapsedTimer timer;
        timer.start();
        QVERIFY(decoder.read(path, QSize(20, 30)).isNull());
        QVERIFY(timer.elapsed() < 3000);
        QVERIFY(kill(hanging, 0) != 0);
        QVERIFY(!decoder.read(path, QSize(20, 30)).isNull());
    }

    void theHelperIsConfined()
    {
        QProcess process;
        process.start(QCoreApplication::applicationFilePath(), {u"--confined"_s});
        QVERIFY(process.waitForFinished());
        QCOMPARE(process.exitStatus(), QProcess::NormalExit);
        QCOMPARE(process.exitCode(), 0); // see main(): a bit for each thing that worked and shouldn't
        Decoder decoder;
        Lab::write(Lab::home + u"/a"_s, picture("png", QSize(40, 60), Qt::green));
        QVERIFY(!decoder.read(Lab::home + u"/a"_s, QSize(20, 30)).isNull());
        QFile status(u"/proc/%1/status"_s.arg(decoder.pid()));
        QVERIFY(status.open(QIODevice::ReadOnly));
        const QByteArray text = status.readAll();
        QVERIFY(text.contains("NoNewPrivs:\t1") && text.contains("Seccomp:\t2"));
    }

    void where()
    {
        Game game = steam(1001);
        const QString cache = Lab::steam() + u"/appcache/librarycache/"_s;
        for (const QString &path : {cache + u"1001/library_600x900.jpg"_s, cache + u"1002/0123abc/library_600x900.jpg"_s, cache + u"1003_library_600x900.jpg"_s, Lab::steam() + u"/userdata/77/config/grid/1001p.png"_s, Lab::steam() + u"/userdata/77/config/grid/3000000001p.jpg"_s})
            Lab::write(path, "x");
        QCOMPARE(Art::files(game), (QStringList{Lab::steam() + u"/userdata/77/config/grid/1001p.png"_s, cache + u"1001/library_600x900.jpg"_s})); // the person's own first
        QCOMPARE(Art::files(steam(1002)).size(), 1);
        QCOMPARE(Art::files(steam(1003)).size(), 1);
        game.key = u"steam:"_s + QString::number(quint64(3000000001u) << 32 | 0x02000000);
        game.shortcut = true;
        QCOMPARE(Art::files(game).size(), 1);
        QVERIFY(Art::address(game).isEmpty()); // no shop knows it
    }

    void whoIsAsked()
    {
        QCOMPARE(Art::address(steam(1001)).toString(), u"https://shared.steamstatic.com/store_item_assets/steam/apps/1001/library_600x900.jpg"_s);
        for (const char *good : {"https://cdn1.epicgames.com/a.jpg", "https://images.gog-statics.com/a.jpg", "https://m.media-amazon.com/images/a.jpg"})
            QVERIFY2(Art::allowed(QUrl(QString::fromLatin1(good))), good);
        for (const char *bad : {"http://cdn1.epicgames.com/a.jpg", "https://epicgames.com.evil.example/a", "https://evilgog.com/a", "https://user@cdn1.epicgames.com/a", "https://cdn1.epicgames.com:8443/a", "file:///etc/passwd", "https://192.168.0.1/a", "ftp://x.gog.com/a", ""})
            QVERIFY2(!Art::allowed(QUrl(QString::fromLatin1(bad))), bad);
    }

    void aLibraryThatPointsElsewhere()
    {
        Game game;
        game.key = u"heroic:legendary:a"_s;
        game.source = u"epic"_s;
        game.art = u"http://192.168.0.1/a.jpg"_s;
        QVERIFY(Art::address(game).isEmpty());
        game.art = u"https://cdn1.epicgames.com/a.jpg"_s;
        QCOMPARE(Art::address(game).host(), u"cdn1.epicgames.com"_s);
    }

    void network()
    {
        Shop shop;
        Art::shop = u"http://127.0.0.1:%1/"_s.arg(shop.serverPort()) + u"%1.jpg"_s;
        const QByteArray jpeg = picture("jpg", QSize(60, 90), Qt::red);
        shop.answer = "HTTP/1.1 200 OK\r\nSet-Cookie: who=ana\r\nContent-Length: " + QByteArray::number(jpeg.size()) + "\r\n\r\n" + jpeg;
        Art art;
        QVERIFY(wait(art, steam(1)).isNull());
        QCOMPARE(shop.asked.size(), 0); // it isn't allowed
        art.setNetwork(true);
        QVERIFY(near(wait(art, steam(1)).pixelColor(30, 45), Qt::red));
        QCOMPARE(shop.asked.size(), 1);
        QVERIFY(shop.asked[0].startsWith("GET /1.jpg HTTP/1.1\r\n"));
        QVERIFY2(!shop.asked[0].toLower().contains("cookie") && !shop.asked[0].contains("ana") && !shop.asked[0].toLower().contains("waldrich") && !shop.asked[0].toLower().contains("referer"), shop.asked[0]);
        QVERIFY2(shop.asked[0].contains("Accept-Language: *\r\n"), shop.asked[0]); // and not the one of the desktop
        QVERIFY(!wait(art, steam(1)).isNull());
        QCOMPARE(shop.asked.size(), 1); // it is kept
        wait(art, steam(2));
        QVERIFY(!shop.asked[1].contains("who="));
        // off again: what is kept is still there
        art.setNetwork(false);
        QVERIFY(!wait(art, steam(1)).isNull());
        QVERIFY(wait(art, steam(9)).isNull());
        QCOMPARE(shop.asked.size(), 2);
        art.setNetwork(true);
        // none there: not asked again and again
        shop.answer = "HTTP/1.1 404 No\r\nContent-Length: 0\r\n\r\n";
        QVERIFY(wait(art, steam(3)).isNull());
        QVERIFY(wait(art, steam(3)).isNull());
        QCOMPARE(shop.asked.size(), 3);
        // sent elsewhere: not followed
        shop.answer = "HTTP/1.1 302 There\r\nLocation: /secret\r\nContent-Length: 0\r\n\r\n";
        QVERIFY(wait(art, steam(4)).isNull());
        QCOMPARE(shop.asked.size(), 4);
        // too much, and no picture at all
        Art::most = 1000;
        shop.answer = "HTTP/1.1 200 OK\r\nContent-Length: 900000\r\n\r\n" + QByteArray(900'000, 'x');
        QVERIFY(wait(art, steam(5)).isNull());
        QVERIFY(!QFile::exists(Art::kept(Art::address(steam(5)))));
        shop.answer = "HTTP/1.1 200 OK\r\nContent-Length: 5\r\n\r\nhello";
        QVERIFY(wait(art, steam(6)).isNull());
        shop.close();
        QVERIFY(wait(art, steam(7)).isNull()); // offline
    }

    void cancelled()
    {
        Art art;
        Lab::write(Lab::home + u"/a"_s, picture("png", QSize(40, 60), Qt::green));
        int answers = 0;
        for (int i = 0; i < 50; ++i)
            art.cancel(art.ask(steam(i), Lab::home + u"/a"_s, QSize(20, 30), [&](const QImage &) { ++answers; }));
        QVERIFY(!wait(art, steam(1), Lab::home + u"/a"_s).isNull());
        QCOMPARE(answers, 0);
    }
};

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "--decoder"))
        return Decoder::main();
    if (argc == 2 && !strcmp(argv[1], "--confined")) {
        if (!confine())
            return 255;
        int worked = 0;
        worked |= open("/etc/passwd", O_RDONLY) >= 0 ? 1 : 0;
        worked |= open("/tmp/waldrich-games-test", O_CREAT | O_WRONLY, 0600) >= 0 ? 2 : 0;
        worked |= socket(AF_INET, SOCK_STREAM, 0) >= 0 || socket(AF_UNIX, SOCK_STREAM, 0) >= 0 ? 4 : 0;
        worked |= kill(getppid(), 0) == 0 ? 8 : 0;
        worked |= open("/proc/self/environ", O_RDONLY) >= 0 ? 16 : 0;
        char *none[] = {nullptr};
        execve("/usr/bin/true", none, none); // when this works, main() never comes back, and says 0: so the others are told first
        worked |= errno == EPERM ? 0 : 32;
        worked |= open("/usr/bin/true", O_RDONLY) >= 0 ? 0 : 64; // its plugins it has to reach
        return worked;
    }
    QGuiApplication app(argc, argv);
    TestCovers test;
    return QTest::qExec(&test, argc, argv);
}
#include "tst_covers.moc"
