// SPDX-License-Identifier: GPL-3.0-or-later
#include "start.h"
#include "entry.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusVariant>
#include <QDir>
#include <QRandomGenerator>

using namespace Qt::StringLiterals;

struct Property {
    QString name;
    QDBusVariant value;
};
struct Extra {
    QString name;
    QList<Property> properties;
};
struct Exec {
    QString path;
    QStringList words, flags;
};
Q_DECLARE_METATYPE(Property)
Q_DECLARE_METATYPE(Extra)
Q_DECLARE_METATYPE(Exec)

static QDBusArgument &operator<<(QDBusArgument &out, const Property &one)
{
    out.beginStructure();
    out << one.name << one.value;
    out.endStructure();
    return out;
}
static const QDBusArgument &operator>>(const QDBusArgument &in, Property &) { return in; }
static QDBusArgument &operator<<(QDBusArgument &out, const Extra &one)
{
    out.beginStructure();
    out << one.name << one.properties;
    out.endStructure();
    return out;
}
static const QDBusArgument &operator>>(const QDBusArgument &in, Extra &) { return in; }
static QDBusArgument &operator<<(QDBusArgument &out, const Exec &one)
{
    out.beginStructure();
    out << one.path << one.words << one.flags;
    out.endStructure();
    return out;
}
static const QDBusArgument &operator>>(const QDBusArgument &in, Exec &) { return in; }

bool Start::has(const QString &program) { return !Entry::program(program).isEmpty(); }

QString Start::unit(const Game &game, const QString &what)
{
    QString id = game.key.section(u':', 1);
    if (game.source == u"own")
        id.prepend(QStringLiteral(APP_ID) + u".own."_s);
    else if (!game.key.startsWith(u"desktop:"_s))
        id = game.key.section(u':', 0, 0);
    if (what != u"start" && game.source != u"steam")
        id = game.key.section(u':', 0, 0);
    QString out;
    for (const char c : id.toUtf8()) // as systemd wants it
        out += (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '.' || c == '_' ? QString(QLatin1Char(c)) : u"\\x%1"_s.arg(uchar(c), 2, 16, QLatin1Char('0'));
    return u"app-%1@%2.service"_s.arg(out.left(180), QString::number(QRandomGenerator::system()->generate64(), 16));
}

QStringList Start::words(const Game &game, const QString &what, bool overlay)
{
    QStringList out = Library::command(game, what);
    if (out.isEmpty() || !has(out[0]))
        return {};
    if (what != u"start")
        return out;
    if (overlay && has(u"mangohud"_s) && (game.source == u"own" || game.source == u"desktop"))
        out.prepend(u"mangohud"_s);
    if (game.terminal) {
        if (!has(u"konsole"_s))
            return {};
        out = QStringList{u"konsole"_s, u"-e"_s} + out;
    }
    if (game.source == u"bottles" && out[0] == u"flatpak") // so that it is known inside too
        out.insert(2, u"--env=WALDRICH_GAMES_KEY="_s + game.key);
    return out;
}

bool Start::run(const Game &game, const QString &what, bool overlay, const QString &token)
{
    qDBusRegisterMetaType<Property>();
    qDBusRegisterMetaType<QList<Property>>();
    qDBusRegisterMetaType<Extra>();
    qDBusRegisterMetaType<QList<Extra>>();
    qDBusRegisterMetaType<Exec>();
    qDBusRegisterMetaType<QList<Exec>>();

    const QStringList command = words(game, what, overlay);
    if (command.isEmpty())
        return false;
    QStringList around;
    if (game.source == u"bottles" && what == u"start")
        around << u"WALDRICH_GAMES_KEY="_s + game.key;
    if (!token.isEmpty() && token.size() < 1000 && !token.contains(u'\n'))
        around << u"XDG_ACTIVATION_TOKEN="_s + token << u"DESKTOP_STARTUP_ID="_s + token;
    QList<Property> properties{
        {u"Type"_s, QDBusVariant(u"exec"_s)},
        {u"ExitType"_s, QDBusVariant(u"cgroup"_s)}, // until the last process of it has ended
        {u"Slice"_s, QDBusVariant(u"app.slice"_s)},
        {u"Description"_s, QDBusVariant(game.name)},
        {u"CollectMode"_s, QDBusVariant(u"inactive-or-failed"_s)},
        {u"ExecStartEx"_s, QDBusVariant(QVariant::fromValue(QList<Exec>{{Entry::program(command[0]), command, {u"no-env-expand"_s}}}))},
    };
    if (!around.isEmpty())
        properties << Property{u"Environment"_s, QDBusVariant(around)};
    const QString folder = what == u"start" && !game.path.isEmpty() && QDir(game.path).exists() ? game.path : QDir::homePath();
    properties << Property{u"WorkingDirectory"_s, QDBusVariant(folder)};
    QDBusMessage message = QDBusMessage::createMethodCall(u"org.freedesktop.systemd1"_s, u"/org/freedesktop/systemd1"_s, u"org.freedesktop.systemd1.Manager"_s, u"StartTransientUnit"_s);
    message << unit(game, what) << u"fail"_s << QVariant::fromValue(properties) << QVariant::fromValue(QList<Extra>());
    const QDBusMessage answer = QDBusConnection::sessionBus().call(message, QDBus::Block, 5000);
    if (answer.type() == QDBusMessage::ErrorMessage)
        qWarning("%s", qPrintable(answer.errorMessage()));
    return answer.type() == QDBusMessage::ReplyMessage;
}
