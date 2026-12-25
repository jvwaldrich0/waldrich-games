// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QHash>
#include <QObject>
#include <QSocketNotifier>
#include <QTimer>
#include <QWindow>
#include <QtQmlIntegration/qqmlintegration.h>
#include <memory>

struct libevdev;

// Game controllers, as the kernel names their buttons. They are only open while they are listened to, and each press becomes a
// key for the window. Nothing asks again and again: the kernel tells.
class Pad : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed)
    Q_PROPERTY(QWindow *window MEMBER m_window NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)

public:
    explicit Pad(QObject *parent = nullptr);
    ~Pad() override;
    bool on() const { return m_on; }
    void setOn(bool on);
    int count() const { return int(m_pads.size()); }
    void event(int type, int code, int value, int low = -32768, int high = 32767); // one of the kernel
    static inline QString folder = QStringLiteral("/dev/input"); // another one only in a test

Q_SIGNALS:
    void changed();
    void pressed(const QString &what); // what has no key: "play", "favourite", "menu", "previous", "next"

private:
    struct Device {
        ~Device();
        int fd = -1;
        libevdev *device = nullptr;
        std::unique_ptr<QSocketNotifier> notifier;
    };
    void find();
    void add(const QString &path);
    void hear(const QString &path);
    void press(int key);
    void hold(int key); // a direction, 0 is none

    bool m_on = false;
    QWindow *m_window = nullptr;
    QHash<QString, std::shared_ptr<Device>> m_pads;
    int m_notes = -1;
    std::unique_ptr<QSocketNotifier> m_plugged;
    QTimer m_again;
    int m_held = 0;
    QHash<int, int> m_axes; // the direction that each one points to
};
