// SPDX-License-Identifier: GPL-3.0-or-later
// The service that knows which game runs. Between the beginning of a game and its end it sleeps.
#include "finder.h"
#include "keeper.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QLocale>
#include <QTranslator>
#include <csignal>
#include <sys/stat.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

int main(int argc, char *argv[])
{
    if (geteuid() == 0) {
        fputs("waldrich-gamesd doesn't run as root.\n", stderr);
        return 1;
    }
    umask(0077);
    QCoreApplication app(argc, argv);
    app.setApplicationName(u"waldrich-gamesd"_s);
    app.setApplicationVersion(QStringLiteral(APP_VERSION));
    QTranslator translator;
    if (translator.load(QLocale(), u"waldrich-games"_s, u"_"_s, u":/i18n"_s))
        app.installTranslator(&translator);
    QCommandLineParser parser;
    parser.setApplicationDescription(u"Knows which game runs, counts its time and holds back notices meanwhile, for Waldrich Games"_s);
    parser.addHelpOption();
    parser.addVersionOption();
    parser.process(app);

    Keeper keeper(Spotter::usual());
    Finder finder(&keeper);
    Answers answers(&finder, QStringLiteral(APP_ID));
    if (!keeper.claim()) {
        qWarning("There is no session bus, or another program has the name " APP_ID);
        return 1;
    }
    keeper.start();
    // What is running is on the disk already, and the desktop lets go of what was held when this program ends, however it ends.
    return app.exec();
}
