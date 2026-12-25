// SPDX-License-Identifier: GPL-3.0-or-later
#include "decoder.h"
#include "desk.h"

#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QApplication>
#include <QIcon>
#include <QLocale>
#include <QQmlApplicationEngine>
#include <QTranslator>
#include <unistd.h>

using namespace Qt::StringLiterals;

// There is one window. The service, the island and a second start ask it to show itself.
class Door : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "io.github.jvwaldrich0.VitroGames.Window")

public:
    using QObject::QObject;

public Q_SLOTS:
    Q_SCRIPTABLE void Show(const QString &page) { Q_EMIT asked(page); } // a list ("recent", "steam"...), the key of a game, or nothing

Q_SIGNALS:
    void asked(const QString &page);
};

int main(int argc, char *argv[])
{
    if (argc == 2 && !qstrcmp(argv[1], "--decoder")) // the helper for pictures
        return Decoder::main();
    if (geteuid() == 0) {
        fputs("Vitro Games doesn't run as root, and doesn't need to.\n", stderr);
        return 1;
    }
    QApplication app(argc, argv);
    app.setOrganizationName(u"vitro-games"_s);
    app.setApplicationName(u"vitro-games"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    app.setDesktopFileName(QStringLiteral(APP_ID));
    app.setApplicationDisplayName(u"Vitro Games"_s);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral(APP_ID), QIcon(u":/icon.svg"_s)));

    QTranslator plurals, translator;
    if (plurals.load(u":/i18n/vitro-games_en.qm"_s)) // "1 day ago", "2 days ago"
        app.installTranslator(&plurals);
    if (translator.load(QLocale(), u"vitro-games"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addVersionOption();
    const QCommandLineOption which(u"page"_s, u"What to show: all, recent, favourites, a source such as steam, or the key of a game"_s, u"page"_s);
    parser.addOption(which);
    parser.process(app);

    Door door;
    const QString name = QStringLiteral(APP_ID) + u".Window"_s;
    auto bus = QDBusConnection::sessionBus();
    bus.registerObject(u"/Window"_s, &door, QDBusConnection::ExportScriptableContents);
    if (bus.isConnected() && !bus.registerService(name)) {
        bus.call(QDBusMessage::createMethodCall(name, u"/Window"_s, name, u"Show"_s) << parser.value(which));
        return 0;
    }
    Desk desk;
    QQmlApplicationEngine engine;
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, &app, [] { QCoreApplication::exit(1); }, Qt::QueuedConnection);
    engine.setInitialProperties({{u"desk"_s, QVariant::fromValue(&desk)}});
    engine.loadFromModule("VitroGames", "Main");
    if (engine.rootObjects().isEmpty())
        return 1;
    const auto come = [&](const QString &page) { QMetaObject::invokeMethod(engine.rootObjects().constFirst(), "come", QVariant(page)); };
    QObject::connect(&door, &Door::asked, &app, come);
    if (parser.isSet(which))
        come(parser.value(which));
    return app.exec();
}

#include "main.moc"
