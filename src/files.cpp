// SPDX-License-Identifier: GPL-3.0-or-later
#include "files.h"

#include <QFile>
#include <QtEndian>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <yaml.h>

int Files::open(const QString &path, qint64 most)
{
    if (!path.startsWith(QLatin1Char('/')) || path.contains(QChar(0)))
        return -1;
    const int fd = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);
    struct stat about;
    if (fd >= 0 && (fstat(fd, &about) || !S_ISREG(about.st_mode) || about.st_size > most)) {
        close(fd);
        return -1;
    }
    return fd;
}

QByteArray Files::read(const QString &path, qint64 most, bool *good)
{
    if (good)
        *good = false;
    const int fd = open(path, most);
    if (fd < 0)
        return {};
    QByteArray out;
    char part[1 << 16];
    ssize_t got = 0;
    while (out.size() <= most && (got = ::read(fd, part, sizeof part)) > 0)
        out.append(part, got);
    close(fd);
    if (got < 0 || out.size() > most)
        return {};
    if (good)
        *good = true;
    return out;
}

bool Files::folder(const QString &path)
{
    struct stat about;
    return path.startsWith(QLatin1Char('/')) && !stat(QFile::encodeName(path).constData(), &about) && S_ISDIR(about.st_mode);
}

bool Files::vdf(const QByteArray &text, const Visit &visit)
{
    Path path;
    QByteArray key;
    bool named = false;
    const char *at = text.constData(), *const end = at + text.size();
    if (text.startsWith("\xef\xbb\xbf"))
        at += 3;
    while (at < end) {
        const char c = *at;
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
            ++at;
        } else if (c == '/' && at + 1 < end && at[1] == '/') {
            while (at < end && *at != '\n')
                ++at;
        } else if (c == '[') { // a condition such as [$WIN32]
            while (at < end && *at != ']' && *at != '\n')
                ++at;
            if (at < end)
                ++at;
        } else if (c == '{') {
            if (!named || path.size() >= Deepest)
                return false;
            path.append(key.toLower());
            named = false;
            ++at;
        } else if (c == '}') {
            if (named || path.isEmpty())
                return false;
            path.removeLast();
            ++at;
        } else {
            QByteArray word;
            if (c == '"') {
                for (++at;; ++at) {
                    if (at >= end)
                        return false;
                    if (*at == '"')
                        break;
                    if (*at == '\\' && at + 1 < end) {
                        ++at;
                        word += *at == 'n' ? '\n' : *at == 't' ? '\t' : *at;
                    } else {
                        word += *at;
                    }
                }
                ++at;
            } else {
                while (at < end && !strchr(" \t\r\n{}\"", *at) && *at)
                    word += *at++;
                if (at < end && !*at)
                    return false;
            }
            if (!named) {
                key = word;
            } else {
                path.append(key.toLower());
                visit(path, word);
                path.removeLast();
            }
            named = !named;
        }
    }
    return path.isEmpty() && !named;
}

bool Files::binaryVdf(const QByteArray &data, const Visit &visit)
{
    Path path;
    qsizetype at = 0;
    const auto word = [&](QByteArray &out) {
        const qsizetype end = data.indexOf('\0', at);
        if (end < 0)
            return false;
        out = data.sliced(at, end - at);
        at = end + 1;
        return true;
    };
    while (at < data.size()) {
        const uchar kind = uchar(data[at++]);
        if (kind == 0x08) {
            if (path.isEmpty())
                return true; // the end of it all
            path.removeLast();
            continue;
        }
        QByteArray key, value;
        if (!word(key))
            return false;
        key = key.toLower();
        const int size = kind == 0x02 || kind == 0x03 || kind == 0x04 || kind == 0x06 ? 4 : kind == 0x07 || kind == 0x0a ? 8 : 0;
        if (kind == 0x00) {
            if (path.size() >= Deepest)
                return false;
            path.append(key);
            continue;
        }
        if (kind == 0x01) {
            if (!word(value))
                return false;
        } else if (size && data.size() - at >= size) {
            value = size == 4 ? QByteArray::number(qFromLittleEndian<qint32>(data.constData() + at)) : QByteArray::number(qFromLittleEndian<quint64>(data.constData() + at));
            at += size;
        } else {
            return false;
        }
        path.append(key);
        visit(path, value);
        path.removeLast();
    }
    return path.isEmpty();
}

bool Files::yaml(const QByteArray &text, const Visit &visit)
{
    struct Level {
        bool list;
        int count = 0;
        bool named = false;
    };
    yaml_parser_t parser;
    if (!yaml_parser_initialize(&parser))
        return false;
    yaml_parser_set_input_string(&parser, reinterpret_cast<const uchar *>(text.constData()), size_t(text.size()));
    Path path;
    QList<Level> levels;
    bool good = true;
    // before a value: its name is the last one of the path
    const auto enter = [&](bool scalar, const QByteArray &word) {
        if (levels.isEmpty())
            return false;
        Level &level = levels.last();
        if (level.list) {
            path.append(QByteArray::number(level.count++));
            return true;
        }
        if (!level.named) { // the name itself
            path.append(scalar ? word : QByteArray());
            level.named = true;
            return false;
        }
        return true;
    };
    const auto leave = [&] {
        if (levels.isEmpty())
            return;
        path.removeLast();
        levels.last().named = false;
    };
    for (bool over = false; good && !over;) {
        yaml_event_t event;
        if (!yaml_parser_parse(&parser, &event)) {
            good = false;
            break;
        }
        switch (event.type) {
        case YAML_SCALAR_EVENT: {
            const QByteArray word(reinterpret_cast<const char *>(event.data.scalar.value), qsizetype(event.data.scalar.length));
            if (enter(true, word)) {
                visit(path, word);
                leave();
            }
            break;
        }
        case YAML_ALIAS_EVENT: // what it stands for isn't put in its place, so nothing can grow without an end
            if (enter(true, {}))
                leave();
            break;
        case YAML_MAPPING_START_EVENT:
        case YAML_SEQUENCE_START_EVENT:
            // a map as the name of something is nothing that a launcher writes
            if (levels.size() >= Deepest || (!enter(false, {}) && !levels.isEmpty()))
                good = false;
            else
                levels.append(Level{event.type == YAML_SEQUENCE_START_EVENT});
            break;
        case YAML_MAPPING_END_EVENT:
        case YAML_SEQUENCE_END_EVENT:
            levels.removeLast();
            leave();
            break;
        case YAML_STREAM_END_EVENT:
            over = true;
            break;
        default:
            break;
        }
        yaml_event_delete(&event);
    }
    yaml_parser_delete(&parser);
    return good;
}
