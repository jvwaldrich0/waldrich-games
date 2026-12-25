// SPDX-License-Identifier: GPL-3.0-or-later
#include "hush.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>

using namespace Qt::StringLiterals;

namespace
{
const QString Notices = u"org.freedesktop.Notifications"_s, NoticesPath = u"/org/freedesktop/Notifications"_s;
const QString Screen = u"org.freedesktop.ScreenSaver"_s, ScreenPath = u"/ScreenSaver"_s;
const QString Power = u"org.kde.Solid.PowerManagement"_s, PowerPath = u"/org/kde/Solid/PowerManagement/PolicyAgent"_s, Agent = u"org.kde.Solid.PowerManagement.PolicyAgent"_s;
constexpr uint ChangeScreen = 4;
}

Hush::Hush(QObject *parent)
    : QObject(parent)
{
    auto bus = QDBusConnection::sessionBus();
    bus.connect(Notices, NoticesPath, u"org.freedesktop.DBus.Properties"_s, u"PropertiesChanged"_s, this, SLOT(noticesChanged(QString, QVariantMap)));
    bus.connect(Power, PowerPath, Agent, u"InhibitionsChanged"_s, this, SLOT(screenChanged()));
    // Another one took over, as after a restart of Plasma: it knows of nothing
    auto *watcher = new QDBusServiceWatcher(this);
    watcher->setConnection(bus);
    watcher->setWatchMode(QDBusServiceWatcher::WatchForOwnerChange);
    watcher->addWatchedService(Notices);
    watcher->addWatchedService(Screen);
    connect(watcher, &QDBusServiceWatcher::serviceOwnerChanged, this, [this](const QString &name, const QString &, const QString &now) {
        Hold &hold = name == Notices ? m_notices : m_screen;
        const bool had = hold.number;
        hold.number = 0;
        hold.asked = false;
        if (!now.isEmpty())
            settle(name == Screen);
        if (had)
            Q_EMIT changed();
    });
}

void Hush::notices(bool hold, const QString &why)
{
    if (!hold)
        m_revoked = false;
    m_notices.wanted = hold;
    m_notices.why = why;
    settle(false);
}

void Hush::screen(bool awake, const QString &why)
{
    m_screen.wanted = awake;
    m_screen.why = why;
    settle(true);
}

void Hush::settle(bool screen)
{
    Hold &hold = screen ? m_screen : m_notices;
    const QString service = screen ? Screen : Notices, path = screen ? ScreenPath : NoticesPath;
    auto bus = QDBusConnection::sessionBus();
    if (hold.number && !hold.wanted) {
        auto message = QDBusMessage::createMethodCall(service, path, service, u"UnInhibit"_s);
        bus.send(message << hold.number);
        hold.number = 0;
        Q_EMIT changed();
        return;
    }
    if (hold.number || !hold.wanted || hold.asked || (!screen && m_revoked))
        return;
    hold.asked = true;
    const auto ask = [this, screen, service, path] {
        Hold &hold = screen ? m_screen : m_notices;
        auto message = QDBusMessage::createMethodCall(service, path, service, u"Inhibit"_s);
        message.setAutoStartService(false);
        message << (screen ? u"Vitro Games"_s : QStringLiteral(APP_ID)) << hold.why;
        if (!screen)
            message << QVariantMap();
        auto *wait = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message, 5000), this);
        connect(wait, &QDBusPendingCallWatcher::finished, this, [this, screen, wait] {
            wait->deleteLater();
            Hold &hold = screen ? m_screen : m_notices;
            const QDBusPendingReply<uint> answer = *wait;
            hold.asked = false;
            if (answer.isError())
                return;
            hold.number = answer.value();
            Q_EMIT changed();
            if (!hold.wanted) // the game has ended in the meantime
                settle(screen);
        });
    };
    if (!screen) {
        ask();
        return;
    }
    auto message = QDBusMessage::createMethodCall(Power, PowerPath, Agent, u"HasInhibition"_s);
    message.setAutoStartService(false);
    auto *wait = new QDBusPendingCallWatcher(bus.asyncCall(message << ChangeScreen, 5000), this);
    connect(wait, &QDBusPendingCallWatcher::finished, this, [this, wait, ask] {
        wait->deleteLater();
        const QDBusPendingReply<bool> answer = *wait;
        if (!m_screen.wanted || (!answer.isError() && answer.value()))
            m_screen.asked = false; // the game does it, or something else; screenChanged() tells when that ends
        else
            ask();
    });
}

void Hush::screenChanged()
{
    settle(true);
}

void Hush::noticesChanged(const QString &interface, const QVariantMap &changes)
{
    // Ours is there, and still nothing is held: the person has let them through. That counts until the game ends.
    if (interface != Notices || !m_notices.number || !changes.contains(u"Inhibited"_s) || changes[u"Inhibited"_s].toBool())
        return;
    m_notices.number = 0;
    m_revoked = true;
    Q_EMIT changed();
}

void Hush::boost(qint64 pid, bool on)
{
    if (pid <= 0 || on == m_boosted.contains(pid))
        return;
    const QString name = u"com.feralinteractive.GameMode"_s;
    auto bus = QDBusConnection::sessionBus();
    if (on) {
        const QStringList there = bus.interface() ? bus.interface()->activatableServiceNames().value() + bus.interface()->registeredServiceNames().value() : QStringList();
        if (!there.contains(name))
            return;
        m_boosted << pid;
    } else {
        m_boosted.remove(pid);
    }
    auto message = QDBusMessage::createMethodCall(name, u"/com/feralinteractive/GameMode"_s, name, on ? u"RegisterGameByPID"_s : u"UnregisterGameByPID"_s);
    bus.send(message << int(QCoreApplication::applicationPid()) << int(pid));
}
