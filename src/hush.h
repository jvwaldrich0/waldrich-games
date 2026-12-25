// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QObject>
#include <QSet>

// Asks the desktop for quiet while a game runs, in the desktop's own ways: Plasma holds the notices and shows that it does,
// and lets the critical ones through. It lets go of all of it by itself when this program is gone, whatever ended it.
class Hush : public QObject
{
    Q_OBJECT

public:
    explicit Hush(QObject *parent = nullptr);
    void notices(bool hold, const QString &why = {});
    void screen(bool awake, const QString &why = {}); // only when nobody else sees to it
    void boost(qint64 pid, bool on); // GameMode, when it is there
    bool holding() const { return m_notices.number; }
    bool revoked() const { return m_revoked; } // the person let them through during this game

Q_SIGNALS:
    void changed();

private Q_SLOTS:
    void noticesChanged(const QString &interface, const QVariantMap &changed);
    void screenChanged();

private:
    struct Hold {
        bool wanted = false, asked = false;
        uint number = 0;
        QString why;
    };
    void settle(bool screen);

    Hold m_notices, m_screen;
    bool m_revoked = false;
    QSet<qint64> m_boosted;
};
