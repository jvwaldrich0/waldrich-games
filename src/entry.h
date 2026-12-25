// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QLocale>
#include <QStringList>

// An entry of the applications menu. Anybody can have written it: its command becomes a list of words for the kernel, and no
// shell ever sees it.
struct Entry {
    QString id, name, icon, path, flatpak, tryExec;
    QStringList categories, command;
    bool shown = false, terminal = false;

    static Entry read(const QString &file, const QString &id, const QLocale &locale);
    // The words of a line, quoted as the specification of Exec= says. Not good: a quote is left open.
    static QStringList words(const QString &line, bool *good = nullptr);
    static QString program(const QString &name); // where it is, or nothing; a name with "/" has to be a whole path
};
