// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QJsonObject>
#include <QList>
#include <QStringList>
#include <functional>

// A game, as the one who installed it describes it.
struct Game {
    QString key; // "steam:620", "heroic:gog:1207658", "lutris:5", "bottles:ID", "desktop:org.kde.kpat", "own:ID"
    QString source; // "steam", "epic", "gog", "amazon", "heroic", "lutris", "bottles", "flatpak", "desktop", "own"
    QString home; // the folder of its launcher
    QString name, icon, folder, prefix, shaders, proton, options;
    QStringList command; // how it is started: a program and its words
    QString path; // where it is started
    QString art, url; // Heroic: the address of its cover
    qint64 size = -1, played = -1, last = 0; // bytes; seconds that the launcher counted, -1 when it doesn't count; seconds since 1970
    bool there = true; // its disk is
    bool ready = true; // nothing of it is still being downloaded
    bool shared = false; // others use its prefix too
    bool shortcut = false; // Steam only knows how to start it
    bool terminal = false;
    QJsonObject json() const;
    static Game from(const QJsonObject &json);
};

// What the person keeps here: added games, favourites, hidden ones.
class Shelf
{
public:
    struct Mark {
        bool favourite = false, hidden = false;
        QString cover; // a picture that was chosen
    };
    struct Own {
        QString id, name, program, arguments, folder;
    };
    QHash<QString, Mark> marks;
    QList<Own> own;
    QJsonObject choices; // of the window
    bool broken = false;

    static QString folder(); // of the data of this app
    static Shelf read();
    static bool change(const std::function<void(Shelf &)> &how);
};

namespace Library
{
// Where each launcher may be: as a normal program, from Flatpak and from Snap.
struct Launcher {
    QString home; // the folder with its files
    QStringList command; // how it is called, or nothing when it isn't installed any more
};
QList<Launcher> steam(), heroic(), lutris(), bottles();
QStringList menus(); // the folders with entries of the applications menu
QList<QByteArray> steamFolders(const QString &home); // its libraries, also on disks that aren't there now

struct Found {
    QList<Game> games; // each one once
    QStringList watch; // files and folders that say when something changes
};
// before: the games as they were last seen, for the names of those on a disk that isn't there
Found read(const Shelf &shelf, const QList<Game> &before = {});

QList<Game> remembered(); // the last list, from the disk
void remember(const QList<Game> &games);

// What a launcher can be asked about a game: "start", "uninstall", "properties", "launcher". Nothing: it can't.
QStringList command(const Game &game, const QString &what);

// The key of the game that a command opens in another launcher, "?" when it opens a launcher but no game that is known, or nothing.
QString opens(const QStringList &command);
bool isNumber(const QString &text);
}
