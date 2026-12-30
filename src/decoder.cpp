// SPDX-License-Identifier: GPL-3.0-or-later
#include "decoder.h"
#include "confine.h"
#include "files.h"

#include <QBuffer>
#include <QColorSpace>
#include <QCoreApplication>
#include <QImageReader>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <vector>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>

using namespace Qt::StringLiterals;

namespace
{
struct Size {
    qint32 width, height;
};
constexpr int Side = 2048; // more is never asked for

bool all(int socket, char *to, size_t size)
{
    while (size) {
        const ssize_t got = recv(socket, to, size, 0);
        if (got < 0 && errno == EINTR)
            continue;
        if (got <= 0)
            return false;
        to += got;
        size -= size_t(got);
    }
    return true;
}
bool put(int socket, const char *from, size_t size)
{
    while (size) {
        const ssize_t sent = send(socket, from, size, MSG_NOSIGNAL);
        if (sent < 0 && errno == EINTR)
            continue;
        if (sent <= 0)
            return false;
        from += sent;
        size -= size_t(sent);
    }
    return true;
}

QImage decode(int file, const QSize &box)
{
    struct stat about;
    if (fstat(file, &about) || about.st_size <= 0 || about.st_size > Decoder::Most)
        return {};
    QByteArray bytes(about.st_size, Qt::Uninitialized);
    if (pread(file, bytes.data(), size_t(bytes.size()), 0) != bytes.size())
        return {};
    // Only these. The others that Qt knows aren't covers, and each one is more that can be wrong.
    const char *format = bytes.startsWith("\xff\xd8\xff") ? "jpeg" : bytes.startsWith("\x89PNG\r\n") ? "png" : bytes.startsWith("RIFF") && bytes.sliced(qMin<qsizetype>(8, bytes.size())).startsWith("WEBP") ? "webp" : nullptr;
    if (!format)
        return {};
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, format);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const QSize whole = reader.size();
    if (whole.isEmpty() || qint64(whole.width()) * whole.height() > 64'000'000)
        return {};
    if (whole.width() > box.width() && whole.height() > box.height())
        reader.setScaledSize(whole.scaled(box, Qt::KeepAspectRatioByExpanding));
    QImage image = reader.read();
    if (image.isNull())
        return {};
    if (image.colorSpace().isValid() && image.colorSpace() != QColorSpace(QColorSpace::SRgb))
        image.convertToColorSpace(QColorSpace::SRgb);
    image = image.scaled(box, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
    return image.copy(QRect(QPoint((image.width() - box.width()) / 2, (image.height() - box.height()) / 2), box)).convertToFormat(QImage::Format_ARGB32_Premultiplied);
}
}

int Decoder::main()
{
    syscall(SYS_close_range, 4, ~0u, 0);
    if (const int none = open("/dev/null", O_RDWR); none >= 0) { // what the decoders say of a broken picture is nothing for the journal
        dup2(none, 1);
        dup2(none, 2);
        close(none);
    }
    int argc = 1;
    char name[] = "waldrich-games", *argv[] = {name, nullptr};
    QCoreApplication app(argc, argv); // for where the plugins are
    QImageReader::setAllocationLimit(256);
    if (!confine())
        return 3;
    for (;;) {
        Size size{};
        iovec part{&size, sizeof size};
        alignas(cmsghdr) char room[CMSG_SPACE(sizeof(int))]{};
        msghdr message{};
        message.msg_iov = &part;
        message.msg_iovlen = 1;
        message.msg_control = room;
        message.msg_controllen = sizeof room;
        const ssize_t got = recvmsg(3, &message, MSG_CMSG_CLOEXEC | MSG_WAITALL);
        if (got < 0 && errno == EINTR)
            continue;
        const cmsghdr *extra = CMSG_FIRSTHDR(&message);
        if (got != sizeof size || !extra || extra->cmsg_type != SCM_RIGHTS)
            return 0; // the window is gone
        int file = -1;
        memcpy(&file, CMSG_DATA(extra), sizeof file);
        const QImage image = decode(file, QSize(size.width, size.height));
        close(file);
        const char good = !image.isNull();
        if (!put(3, &good, 1))
            return 0;
        for (int y = 0; good && y < image.height(); ++y)
            if (!put(3, reinterpret_cast<const char *>(image.constScanLine(y)), size_t(image.width()) * 4))
                return 0;
    }
}

Decoder::~Decoder() { stop(); }

void Decoder::stop()
{
    if (m_socket >= 0)
        close(m_socket);
    if (m_pid > 0) {
        kill(m_pid, SIGKILL);
        while (waitpid(m_pid, nullptr, 0) < 0 && errno == EINTR) { }
    }
    m_socket = -1;
    m_pid = 0;
}

bool Decoder::start()
{
    int ends[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends))
        return false;
    posix_spawn_file_actions_t actions;
    posix_spawn_file_actions_init(&actions);
    posix_spawn_file_actions_adddup2(&actions, ends[1], 3);
    char program[] = "/proc/self/exe", word[] = "--decoder", *argv[] = {program, word, nullptr};
    std::vector<QByteArray> kept{"LC_ALL=C.UTF-8", "QT_LOGGING_RULES=*=false"};
    for (const char *name : {"QT_PLUGIN_PATH", "ASAN_OPTIONS", "LD_LIBRARY_PATH"})
        if (qEnvironmentVariableIsSet(name))
            kept.push_back(QByteArray(name) + '=' + qgetenv(name));
    std::vector<char *> around;
    for (QByteArray &one : kept)
        around.push_back(one.data());
    around.push_back(nullptr);
    pid_t pid = 0;
    const int wrong = posix_spawn(&pid, program, &actions, nullptr, argv, around.data());
    posix_spawn_file_actions_destroy(&actions);
    close(ends[1]);
    if (wrong) {
        close(ends[0]);
        return false;
    }
    m_pid = pid;
    m_socket = ends[0];
    return true;
}

QImage Decoder::read(const QString &path, const QSize &size)
{
    if (size.isEmpty() || size.width() > Side || size.height() > Side)
        return {};
    const int file = Files::open(path, Most);
    if (file < 0)
        return {};
    QImage out;
    if (m_socket >= 0 || start()) {
        timeval wait{patience / 1000, patience % 1000 * 1000};
        setsockopt(m_socket, SOL_SOCKET, SO_RCVTIMEO, &wait, sizeof wait);
        Size box{size.width(), size.height()};
        iovec part{&box, sizeof box};
        alignas(cmsghdr) char room[CMSG_SPACE(sizeof(int))]{};
        msghdr message{};
        message.msg_iov = &part;
        message.msg_iovlen = 1;
        message.msg_control = room;
        message.msg_controllen = sizeof room;
        cmsghdr *extra = CMSG_FIRSTHDR(&message);
        extra->cmsg_level = SOL_SOCKET;
        extra->cmsg_type = SCM_RIGHTS;
        extra->cmsg_len = CMSG_LEN(sizeof(int));
        memcpy(CMSG_DATA(extra), &file, sizeof file);
        char good = 0;
        bool answered = sendmsg(m_socket, &message, MSG_NOSIGNAL) == ssize_t(sizeof box) && all(m_socket, &good, 1);
        if (answered && good) {
            out = QImage(size, QImage::Format_ARGB32_Premultiplied);
            for (int y = 0; answered && y < size.height(); ++y)
                answered = all(m_socket, reinterpret_cast<char *>(out.scanLine(y)), size_t(size.width()) * 4);
        }
        if (!answered) {
            stop();
            out = {};
        }
    }
    close(file);
    return out;
}
