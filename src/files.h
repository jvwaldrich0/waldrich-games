// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QByteArray>
#include <QString>
#include <functional>

// The files of the launchers belong to them, change at any moment and may be broken. They are only ever read, whole and at
// once, and never opened in a way that waits: no pipe or device in their place, no file without an end.
namespace Files
{
constexpr qint64 Most = 64 << 20;
int open(const QString &path, qint64 most = Most); // for reading, a normal file no bigger than that, or -1
QByteArray read(const QString &path, qint64 most = Most, bool *good = nullptr);
bool folder(const QString &path); // it is there, and a folder

// Each value with the names that lead to it. The names are in small letters, because the launchers aren't consistent.
using Path = QList<QByteArray>;
using Visit = std::function<void(const Path &path, const QByteArray &value)>;
constexpr int Deepest = 64;
bool vdf(const QByteArray &text, const Visit &visit); // Valve's text; false: it is broken from there on
bool binaryVdf(const QByteArray &data, const Visit &visit); // shortcuts.vdf; numbers are given as text
bool yaml(const QByteArray &text, const Visit &visit); // names as they are written; items of a list are "0", "1"...
}
