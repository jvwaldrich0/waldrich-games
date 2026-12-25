// SPDX-License-Identifier: GPL-3.0-or-later
#include "times.h"
#include "files.h"
#include "library.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <algorithm>
#include <sys/stat.h>
#include <time.h>

using namespace Qt::StringLiterals;

QString Times::path() { return Shelf::folder() + u"/time.json"_s; }

qint64 Times::clock()
{
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now); // of Linux: without the time in suspend
    return qint64(now.tv_sec) * 1000 + now.tv_nsec / 1'000'000;
}

QString Times::thisBoot() { return QString::fromLatin1(Files::read(u"/proc/sys/kernel/random/boot_id"_s, 100).trimmed()); }

void Times::end(const Session &session, qint64 at, qint64 wall)
{
    Total &total = totals[session.key];
    total.name = session.name;
    total.seconds += qMax(0LL, at - session.from) / 1000;
    total.last = qMax(total.last, wall);
    ++total.sessions;
}

Times Times::read()
{
    Times out;
    if (!QFile::exists(path()))
        return out;
    const QJsonDocument document = QJsonDocument::fromJson(Files::read(path()));
    if (!document.isObject()) {
        out.broken = true;
        return out;
    }
    const QJsonObject json = document.object(), totals = json[u"totals"_s].toObject();
    for (auto it = totals.begin(); it != totals.end(); ++it)
        out.totals.insert(it.key(), {it.value()[u"name"_s].toString(), qMax(0LL, it.value()[u"seconds"_s].toInteger()), it.value()[u"last"_s].toInteger(), it.value()[u"sessions"_s].toInt()});
    const QJsonArray now = json[u"now"_s].toArray();
    for (const QJsonValue &one : now) {
        Session session{one[u"key"_s].toString(), one[u"name"_s].toString(), {}, one[u"from"_s].toInteger(), one[u"beat"_s].toInteger(), one[u"since"_s].toInteger(), one[u"seen"_s].toInteger()};
        for (const QJsonValue &mark : one[u"marks"_s].toArray())
            session.marks << mark.toString();
        if (!session.key.isEmpty())
            out.now << session;
    }
    out.boot = json[u"boot"_s].toString();
    out.hold = json[u"hold"_s].toBool(false);
    out.awake = json[u"awake"_s].toBool(true);
    out.boost = json[u"boost"_s].toBool(true);
    out.overlay = json[u"overlay"_s].toBool(false);
    return out;
}

bool Times::write() const
{
    if (broken)
        return false;
    QJsonObject all;
    for (auto it = totals.cbegin(); it != totals.cend(); ++it)
        all[it.key()] = QJsonObject{{u"name"_s, it->name}, {u"seconds"_s, it->seconds}, {u"last"_s, it->last}, {u"sessions"_s, it->sessions}};
    QJsonArray running;
    for (const Session &one : now)
        running << QJsonObject{{u"key"_s, one.key}, {u"name"_s, one.name}, {u"marks"_s, QJsonArray::fromStringList(one.marks)}, {u"from"_s, one.from}, {u"beat"_s, one.beat}, {u"since"_s, one.since}, {u"seen"_s, one.seen}};
    const QByteArray text = QJsonDocument(QJsonObject{{u"totals"_s, all}, {u"now"_s, running}, {u"boot"_s, boot}, {u"hold"_s, hold}, {u"awake"_s, awake}, {u"boost"_s, boost}, {u"overlay"_s, overlay}}).toJson(QJsonDocument::Compact);
    if (!QDir().mkpath(Shelf::folder()))
        return false;
    chmod(QFile::encodeName(Shelf::folder()).constData(), 0700);
    QSaveFile file(path());
    return file.open(QIODevice::WriteOnly) && file.setPermissions(QFile::ReadOwner | QFile::WriteOwner) && file.write(text) == text.size() && file.commit();
}
