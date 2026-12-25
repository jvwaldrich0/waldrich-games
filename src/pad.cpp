// SPDX-License-Identifier: GPL-3.0-or-later
#include "pad.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QKeyEvent>
#include <cerrno>
#include <fcntl.h>
#include <libevdev/libevdev.h>
#include <sys/inotify.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

Pad::Device::~Device()
{
    notifier.reset();
    libevdev_free(device);
    if (fd >= 0)
        close(fd);
}

Pad::Pad(QObject *parent)
    : QObject(parent)
{
    connect(&m_again, &QTimer::timeout, this, [this] {
        m_again.setInterval(110);
        press(m_held);
    });
}

Pad::~Pad() { setOn(false); }

void Pad::setOn(bool on)
{
    if (on == m_on)
        return;
    m_on = on;
    hold(0);
    m_axes.clear();
    if (on) {
        m_notes = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
        inotify_add_watch(m_notes, QFile::encodeName(folder).constData(), IN_CREATE | IN_ATTRIB); // udev gives the right to read it a moment later
        m_plugged = std::make_unique<QSocketNotifier>(m_notes, QSocketNotifier::Read);
        connect(m_plugged.get(), &QSocketNotifier::activated, this, [this] {
            char buffer[4096];
            while (::read(m_notes, buffer, sizeof buffer) > 0) { }
            find();
        });
        find();
    } else {
        m_plugged.reset();
        if (m_notes >= 0)
            close(m_notes);
        m_notes = -1;
        m_pads.clear();
    }
    Q_EMIT changed();
}

void Pad::find()
{
    const auto all = QDir(folder).entryList({u"event*"_s}, QDir::System | QDir::Files);
    for (const QString &name : all)
        if (!m_pads.contains(folder + u'/' + name))
            add(folder + u'/' + name);
}

void Pad::add(const QString &path)
{
    auto pad = std::make_shared<Device>();
    pad->fd = open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    // Only what has the button that every controller has: a keyboard or a mouse is closed again unheard
    if (pad->fd < 0 || libevdev_new_from_fd(pad->fd, &pad->device) < 0 || !libevdev_has_event_code(pad->device, EV_KEY, BTN_SOUTH) || !libevdev_has_event_code(pad->device, EV_ABS, ABS_X))
        return;
    pad->notifier = std::make_unique<QSocketNotifier>(pad->fd, QSocketNotifier::Read);
    connect(pad->notifier.get(), &QSocketNotifier::activated, this, [this, path] { hear(path); });
    m_pads[path] = pad;
    Q_EMIT changed();
}

void Pad::hear(const QString &path)
{
    const std::shared_ptr<Device> pad = m_pads.value(path); // it stays while its events are told
    if (!pad)
        return;
    input_event one;
    int got;
    while ((got = libevdev_next_event(pad->device, LIBEVDEV_READ_FLAG_NORMAL, &one)) >= 0) {
        if (got == LIBEVDEV_READ_STATUS_SYNC) { // some were lost: what was held may not be any more
            while (libevdev_next_event(pad->device, LIBEVDEV_READ_FLAG_SYNC, &one) == LIBEVDEV_READ_STATUS_SYNC) { }
            hold(0);
            continue;
        }
        event(one.type, one.code, one.value, libevdev_get_abs_minimum(pad->device, one.code), libevdev_get_abs_maximum(pad->device, one.code));
        if (!m_on)
            return;
    }
    if (got != -EAGAIN) { // unplugged
        hold(0);
        pad->notifier->setEnabled(false);
        m_pads.remove(path);
        Q_EMIT changed();
    }
}

void Pad::event(int type, int code, int value, int low, int high)
{
    if (type == EV_KEY && value == 1) {
        switch (code) {
        case BTN_SOUTH: return press(Qt::Key_Return);
        case BTN_EAST: return press(Qt::Key_Escape);
        case BTN_NORTH: return Q_EMIT pressed(u"favourite"_s);
        case BTN_WEST: return Q_EMIT pressed(u"menu"_s);
        case BTN_TL: return Q_EMIT pressed(u"previous"_s);
        case BTN_TR: return Q_EMIT pressed(u"next"_s);
        case BTN_START: return Q_EMIT pressed(u"play"_s);
        default: break;
        }
    }
    const int buttons[][2] = {{BTN_DPAD_UP, Qt::Key_Up}, {BTN_DPAD_DOWN, Qt::Key_Down}, {BTN_DPAD_LEFT, Qt::Key_Left}, {BTN_DPAD_RIGHT, Qt::Key_Right}};
    for (const auto &[button, key] : buttons)
        if (type == EV_KEY && code == button)
            return hold(value ? key : 0);
    if (type != EV_ABS || (code != ABS_X && code != ABS_Y && code != ABS_HAT0X && code != ABS_HAT0Y) || high <= low)
        return;
    const double at = (2.0 * value - low - high) / (double(high) - low); // from -1 to 1
    const bool flat = code == ABS_X || code == ABS_HAT0X;
    const int before = m_axes.value(code), limit = qAbs(at) > (before ? 0.4 : 0.6); // it doesn't tremble at the edge
    const int now = !limit ? 0 : flat ? (at < 0 ? Qt::Key_Left : Qt::Key_Right) : (at < 0 ? Qt::Key_Up : Qt::Key_Down);
    if (now == before)
        return;
    m_axes[code] = now;
    hold(now);
}

void Pad::hold(int key)
{
    m_held = key;
    m_again.stop();
    if (key) {
        press(key);
        m_again.start(420);
    }
}

void Pad::press(int key)
{
    if (!m_on || !m_window)
        return;
    // as if it came from the keyboard, but only for this window
    for (const QEvent::Type type : {QEvent::KeyPress, QEvent::KeyRelease}) {
        QKeyEvent event(type, key, Qt::NoModifier, key == Qt::Key_Return ? u"\r"_s : QString());
        QCoreApplication::sendEvent(m_window, &event);
    }
}
