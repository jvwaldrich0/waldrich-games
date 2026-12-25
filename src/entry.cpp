// SPDX-License-Identifier: GPL-3.0-or-later
#include "entry.h"
#include "files.h"
#include "text.h"

#include <QFileInfo>
#include <QStandardPaths>

using namespace Qt::StringLiterals;

namespace
{
QString unescape(const QByteArray &value)
{
    QByteArray out;
    for (qsizetype i = 0; i < value.size(); ++i) {
        if (value[i] != '\\' || i + 1 == value.size()) {
            out += value[i];
            continue;
        }
        const char c = value[++i];
        out += c == 's' ? " " : c == 'n' ? "\n" : c == 't' ? "\t" : c == 'r' ? "\r" : c == '\\' ? "\\" : c == ';' ? "\\;" : QByteArray("\\") + c;
    }
    return QString::fromUtf8(out);
}
}

QStringList Entry::words(const QString &line, bool *good)
{
    QStringList out;
    QString word;
    bool any = false, quoted = false;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (quoted) {
            if (c == u'"')
                quoted = false;
            else if (c == u'\\' && i + 1 < line.size() && u"\"`$\\"_s.contains(line[i + 1]))
                word += line[++i];
            else
                word += c;
        } else if (c == u'"') {
            quoted = any = true;
        } else if (c == u' ' || c == u'\t' || c == u'\n') {
            if (any)
                out << word;
            word.clear();
            any = false;
        } else {
            if (c == u'\\' && i + 1 < line.size()) // not allowed here, but written by many
                word += line[++i];
            else
                word += c;
            any = true;
        }
    }
    if (any)
        out << word;
    if (good)
        *good = !quoted;
    return out;
}

QString Entry::program(const QString &name)
{
    if (name.contains(u'/')) {
        const QFileInfo file(name);
        return file.isAbsolute() && file.isFile() && file.isExecutable() ? name : QString();
    }
    return name.isEmpty() ? QString() : QStandardPaths::findExecutable(name);
}

Entry Entry::read(const QString &file, const QString &id, const QLocale &locale)
{
    Entry out;
    out.id = id;
    const QByteArray text = Files::read(file, 1 << 20);
    const QByteArray full = locale.name().toUtf8(), language = full.first(qMax<qsizetype>(0, full.indexOf('_')));
    QString exec;
    int nameRank = -1;
    bool inside = false, application = false, hidden = false;
    for (const QByteArray &raw : text.split('\n')) {
        const QByteArray line = raw.trimmed();
        if (line.startsWith('[')) {
            if (inside)
                break; // the actions come after it
            inside = line == "[Desktop Entry]";
            continue;
        }
        const qsizetype equals = line.indexOf('=');
        if (!inside || equals < 1 || line.startsWith('#'))
            continue;
        const QByteArray key = line.first(equals).trimmed(), value = line.sliced(equals + 1).trimmed();
        if (key == "Name" || key.startsWith("Name[")) {
            const QByteArray which = key == "Name" ? QByteArray() : key.sliced(5).chopped(key.endsWith(']') ? 1 : 0);
            const int rank = which.isEmpty() ? 0 : which == full ? 2 : !language.isEmpty() && which == language ? 1 : -1;
            if (rank > nameRank) {
                nameRank = rank;
                out.name = Text::name(unescape(value).toUtf8());
            }
        } else if (key == "Type")
            application = value == "Application";
        else if (key == "Exec")
            exec = unescape(value);
        else if (key == "Icon")
            out.icon = unescape(value);
        else if (key == "Path")
            out.path = unescape(value);
        else if (key == "TryExec")
            out.tryExec = unescape(value);
        else if (key == "Categories")
            out.categories = QString::fromUtf8(value).split(u';', Qt::SkipEmptyParts);
        else if (key == "X-Flatpak")
            out.flatpak = QString::fromUtf8(value);
        else if (key == "Terminal")
            out.terminal = value == "true";
        else if (key == "NoDisplay" || key == "Hidden")
            hidden = hidden || value == "true";
    }
    bool good = false;
    const QStringList words = Entry::words(exec, &good);
    for (const QString &word : words) {
        if (word == u"%i") {
            if (!out.icon.isEmpty())
                out.command << u"--icon"_s << out.icon;
            continue;
        }
        QString text;
        bool code = false; // it has one, and nothing may be left of the word
        for (qsizetype i = 0; i < word.size(); ++i) {
            if (word[i] != u'%' || i + 1 == word.size()) {
                text += word[i];
                continue;
            }
            const QChar c = word[++i];
            code = true;
            text += c == u'%' ? u"%"_s : c == u'c' ? out.name : c == u'k' ? file : QString(); // there is no file to open
        }
        if (!code || !text.isEmpty())
            out.command << text;
    }
    if (!good)
        out.command.clear();
    out.shown = application && !hidden && !out.name.isEmpty() && !out.command.isEmpty();
    return out;
}
