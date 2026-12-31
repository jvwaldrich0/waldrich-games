// SPDX-License-Identifier: GPL-3.0-or-later
#include "finder.h"
#include "keeper.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
QString plain(const QString &text) // for searching: small letters without their marks
{
    QString out;
    for (const QChar c : text.normalized(QString::NormalizationForm_KD))
        if (c.category() != QChar::Mark_NonSpacing)
            out += c.toCaseFolded();
    return out;
}
}

QList<Found> Finder::match(const QString &words, int most) const
{
    const QString typed = plain(words);
    const QStringList all = typed.split(u' ');
    QList<Found> out;
    for (const Keeper::Played &game : m_keeper->games()) {
        const QString name = plain(game.name);
        if (std::ranges::all_of(all, [&](const QString &word) { return name.contains(word); }))
            out << Found{.id = game.key, .title = game.name, .subtitle = tr("Play"), .close = name.startsWith(typed)};
    }
    std::ranges::stable_partition(out, &Found::close);
    return out.first(qMin<qsizetype>(most, out.size()));
}

QList<Found> Finder::recent(int most) const
{
    QList<Found> out;
    for (const Keeper::Played &game : m_keeper->games())
        if (game.last && out.size() < most)
            out << Found{.id = game.key, .title = game.name, .subtitle = tr("Play"), .time = game.last};
    return out;
}

void Finder::run(const QString &id, const QString &, const QString &token)
{
    const QString wrong = m_keeper->Start(id, token);
    if (wrong.isEmpty() || wrong == u"running" || wrong == u"unknown")
        return;
    // it can't be started: its page is there to say more
    const QString window = QStringLiteral(APP_ID) + u".Window"_s;
    QDBusConnection::sessionBus().send(QDBusMessage::createMethodCall(window, u"/Window"_s, window, u"Show"_s) << id);
}
