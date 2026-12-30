// SPDX-License-Identifier: GPL-3.0-or-later
#include "art.h"
#include "files.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QNetworkCookieJar>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUrlQuery>

using namespace Qt::StringLiterals;

namespace
{
QString cache() { return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + u"/waldrich-games/covers"_s; }
QString hash(const QString &text) { return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha256).toHex()); }
constexpr int Week = 7 * 86400;
}

Art::Art(QObject *parent)
    : QObject(parent)
    , m_thread(QThread::create([this] { work(); }))
{
    m_thread->start(QThread::LowPriority);
}

Art::~Art()
{
    {
        const QMutexLocker lock(&m_mutex);
        m_end = true;
        m_jobs.clear();
        m_wake.wakeAll();
    }
    m_thread->wait();
    delete m_thread;
}

quint64 Art::ask(const Game &game, const QString &chosen, const QSize &size, Done done)
{
    const quint64 id = ++m_last;
    m_wanted << id;
    const QMutexLocker lock(&m_mutex);
    m_jobs.append({id, game, chosen, size, std::move(done)});
    m_wake.wakeOne();
    return id;
}

void Art::cancel(quint64 id)
{
    m_wanted.remove(id);
    const QMutexLocker lock(&m_mutex);
    m_jobs.removeIf([id](const Job &job) { return job.id == id; });
}

QImage Art::picture(const QString &path, const QSize &size)
{
    const QMutexLocker busy(&m_busy);
    return m_decoder.read(path, size);
}

void Art::work()
{
    for (;;) {
        Job job;
        {
            const QMutexLocker lock(&m_mutex);
            while (m_jobs.isEmpty() && !m_end)
                m_wake.wait(&m_mutex);
            if (m_end)
                return;
            job = m_jobs.takeLast();
        }
        QImage image;
        QStringList all = files(job.game);
        if (!job.chosen.isEmpty())
            all.prepend(job.chosen);
        if (const QUrl url = address(job.game); !url.isEmpty())
            all << kept(url);
        for (const QString &path : std::as_const(all))
            if (image = picture(path, job.size); !image.isNull())
                break;
        QMetaObject::invokeMethod(this, [this, job = std::move(job), image] { finish(job, image); }, Qt::QueuedConnection);
    }
}

void Art::finish(const Job &job, const QImage &image)
{
    if (!m_wanted.contains(job.id))
        return;
    if (image.isNull() && m_network && !job.fetched && !address(job.game).isEmpty()) {
        fetch(job);
        return;
    }
    m_wanted.remove(job.id);
    job.done(image);
}

QStringList Art::files(const Game &game)
{
    QStringList out;
    if (game.source == u"steam") {
        const quint64 id = game.key.sliced(6).toULongLong();
        const QString number = QString::number(game.shortcut ? id >> 32 : id);
        const auto people = QDir(game.home + u"/userdata"_s).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &one : people)
            for (const char *kind : {"png", "jpg", "jpeg", "webp"})
                out << game.home + u"/userdata/"_s + one + u"/config/grid/"_s + number + u"p."_s + QLatin1StringView(kind);
        const QString all = game.home + u"/appcache/librarycache/"_s, own = all + number;
        out << own + u"/library_600x900.jpg"_s << own + u"/library_capsule.jpg"_s;
        const auto folders = QDir(own).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &one : folders)
            out << own + u'/' + one + u"/library_600x900.jpg"_s << own + u'/' + one + u"/library_capsule.jpg"_s;
        out << own + u"_library_600x900.jpg"_s;
    } else if (game.key.startsWith(u"heroic:"_s) && !game.art.isEmpty()) {
        const QString images = game.home + u"/images-cache/"_s;
        out << images + hash(game.art + u"?h=400&resize=1&w=300"_s) << images + hash(game.art);
        if (const QUrl url(game.art); url.isLocalFile())
            out << url.toLocalFile();
        else if (game.art.startsWith(u'/'))
            out << game.art;
    } else if (game.source == u"lutris" && !game.url.isEmpty()) {
        const QString cached = game.home.contains(u"/.var/app/"_s) ? game.home.chopped(12) + u"/cache/lutris"_s : QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + u"/lutris"_s; // "/data/lutris"
        for (const QString &folder : {game.home, cached})
            out << folder + u"/coverart/"_s + game.url + u".jpg"_s;
    } else if (game.source == u"bottles" && game.art.startsWith(u'/')) {
        out << game.art;
    }
    out.removeIf([](const QString &path) { return !QFile::exists(path); });
    return out;
}

bool Art::allowed(const QUrl &url)
{
    static const QStringList hosts{u"shared.steamstatic.com"_s, u".epicgames.com"_s, u".unrealengine.com"_s, u".gog.com"_s, u".gog-statics.com"_s, u".media-amazon.com"_s, u".ssl-images-amazon.com"_s};
    const QString host = url.host();
    return url.isValid() && url.scheme() == u"https" && url.userInfo().isEmpty() && url.port(443) == 443
        && std::ranges::any_of(hosts, [&](const QString &one) { return one.startsWith(u'.') ? host.endsWith(one) : host == one; });
}

QUrl Art::address(const Game &game)
{
    if (game.source == u"steam" && !game.shortcut)
        return QUrl(shop.arg(game.key.sliced(6)));
    if (game.key.startsWith(u"heroic:"_s))
        if (QUrl url(game.art); allowed(url)) {
            url.setFragment({});
            if (game.source == u"epic" && !url.hasQuery())
                url.setQuery(u"h=900&resize=1&w=600"_s);
            return url;
        }
    return {};
}

QString Art::kept(const QUrl &url) { return cache() + u'/' + hash(url.toString(QUrl::FullyEncoded)); }

void Art::fetch(const Job &job)
{
    const QUrl url = address(job.game);
    const QFileInfo none(kept(url) + u".none"_s);
    if (none.exists() && none.lastModified().secsTo(QDateTime::currentDateTime()) < Week) { // the shop has none
        m_wanted.remove(job.id);
        job.done({});
        return;
    }
    if (!m_waiting.contains(url))
        m_urls << url;
    m_waiting[url] << job;
    next();
}

void Art::next()
{
    while (m_loading < 3 && !m_urls.isEmpty()) {
        const QUrl url = m_urls.takeLast();
        // who has scrolled on doesn't need it any more
        if (std::ranges::none_of(m_waiting.value(url), [&](const Job &job) { return m_wanted.contains(job.id); })) {
            m_waiting.remove(url);
            continue;
        }
        if (!m_net) {
            m_net = new QNetworkAccessManager(this);
            m_net->setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy); // nowhere else than asked
        }
        QNetworkRequest request(url);
        request.setTransferTimeout(20'000);
        request.setRawHeader("Accept-Language", "*"); // else Qt tells the one of the desktop
        request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        QNetworkReply *reply = m_net->get(request);
        reply->setReadBufferSize(most + 1);
        ++m_loading;
        connect(reply, &QNetworkReply::readyRead, this, [reply] {
            if (reply->bytesAvailable() > most)
                reply->abort();
        });
        connect(reply, &QNetworkReply::finished, this, [this, reply, url] {
            --m_loading;
            reply->deleteLater();
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray bytes = reply->error() == QNetworkReply::NoError && status == 200 ? reply->read(most) : QByteArray();
            const QString path = kept(url);
            QDir().mkpath(cache());
            if (!bytes.isEmpty()) {
                QSaveFile file(path);
                if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size())
                    file.commit();
            } else if (status == 404 || status == 403) {
                QFile none(path + u".none"_s);
                if (!none.open(QIODevice::WriteOnly))
                    qWarning("%s can't be written", qPrintable(cache()));
            }
            for (Job job : m_waiting.take(url)) {
                if (!m_wanted.contains(job.id))
                    continue;
                if (bytes.isEmpty()) {
                    m_wanted.remove(job.id);
                    job.done({});
                    continue;
                }
                job.fetched = true;
                const QMutexLocker lock(&m_mutex);
                m_jobs << job;
                m_wake.wakeOne();
            }
            next();
        });
    }
}
