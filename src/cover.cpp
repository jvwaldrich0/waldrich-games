// SPDX-License-Identifier: GPL-3.0-or-later
#include "cover.h"

#include <QCache>
#include <QCryptographicHash>
#include <QPainter>
#include <QPainterPath>
#include <QQuickWindow>

using namespace Qt::StringLiterals;

static QCache<QString, QImage> &seen() // the last ones, by their size in kB
{
    static QCache<QString, QImage> cache(64 << 10);
    return cache;
}

Cover::Cover(QQuickItem *parent)
    : QQuickPaintedItem(parent)
{
    connect(this, &Cover::changed, this, &Cover::ask);
    connect(this, &Cover::textScaleChanged, this, [this] { update(); });
}

Cover::~Cover()
{
    if (m_desk && m_job)
        m_desk->art()->cancel(m_job);
}

void Cover::componentComplete()
{
    QQuickPaintedItem::componentComplete();
    ask();
}

void Cover::geometryChange(const QRectF &now, const QRectF &was)
{
    QQuickPaintedItem::geometryChange(now, was);
    ask();
}

void Cover::ask()
{
    if (!isComponentComplete() || !m_desk || width() < 1 || height() < 1)
        return;
    // In steps, or each point that the window grows would decode all of them again
    const qreal ratio = window() ? window()->effectiveDevicePixelRatio() : 1;
    const int wide = qBound(32, int(std::ceil(width() * ratio / 64)) * 64, 1024);
    const QSize size(wide, qBound(32, int(std::round(wide * height() / width() / 8)) * 8, 1536));
    const QString key = m_key + u'?' + QString::number(m_stamp) + u'?' + QString::number(size.width()) + u'x' + QString::number(size.height());
    if (key == m_asked)
        return;
    const bool other = !m_asked.startsWith(m_key + u'?' + QString::number(m_stamp) + u'?');
    m_asked = key;
    if (m_job)
        m_desk->art()->cancel(m_job);
    m_job = 0;
    const Game game = m_desk->game(m_key);
    m_name = game.name;
    // A path in an entry can be anything, so only names from the theme become an icon here
    m_icon = game.icon.isEmpty() || game.icon.startsWith(u'/') ? QIcon() : QIcon::fromTheme(game.icon);
    if (other)
        m_image = {};
    update();
    if (const QImage *image = seen().object(key)) {
        m_image = *image;
        Q_EMIT answered();
        return;
    }
    Q_EMIT answered();
    if (game.key.isEmpty())
        return;
    m_job = m_desk->art()->ask(game, m_desk->chosenCover(m_key), size, [this, key](const QImage &image) {
        m_job = 0;
        if (image.isNull())
            return;
        m_image = image;
        seen().insert(key, new QImage(image), qMax<qsizetype>(1, image.sizeInBytes() >> 10));
        update();
        Q_EMIT answered();
    });
}

void Cover::paint(QPainter *painter)
{
    const QRectF box(0, 0, width(), height());
    painter->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    painter->setPen(Qt::NoPen);
    if (!m_image.isNull()) {
        QBrush brush(m_image);
        const double scale = qMax(box.width() / m_image.width(), box.height() / m_image.height());
        QTransform place = QTransform::fromScale(scale, scale);
        place *= QTransform::fromTranslate((box.width() - m_image.width() * scale) / 2, (box.height() - m_image.height() * scale) / 2);
        brush.setTransform(place);
        painter->setBrush(brush);
        painter->drawRoundedRect(box, m_radius, m_radius);
        return;
    }
    const QByteArray sum = QCryptographicHash::hash(m_name.toUtf8(), QCryptographicHash::Md5);
    const int hue = (uchar(sum[0]) << 8 | uchar(sum[1])) % 360;
    QLinearGradient colors(box.topLeft(), box.bottomRight());
    colors.setColorAt(0, QColor::fromHsv(hue, 120, 150));
    colors.setColorAt(1, QColor::fromHsv((hue + 40) % 360, 150, 75));
    painter->setBrush(colors);
    painter->drawRoundedRect(box, m_radius, m_radius);
    const bool icon = !m_icon.isNull();
    if (icon) {
        const qreal side = qMin(box.width(), box.height()) * (m_small ? 0.7 : 0.5);
        const QPointF at(box.center().x() - side / 2, m_small ? box.center().y() - side / 2 : box.height() * 0.42 - side / 2);
        m_icon.paint(painter, QRectF(at, QSizeF(side, side)).toRect());
    }
    painter->setPen(QColor(255, 255, 255, 235));
    QFont font = painter->font();
    font.setWeight(QFont::DemiBold);
    if (m_small) {
        if (icon)
            return;
        font.setPixelSize(qMax(10, int(box.height() * 0.42)));
        painter->setFont(font);
        painter->drawText(box, Qt::AlignCenter, m_name.left(1).toUpper());
        return;
    }
    font.setPixelSize(qBound(qRound(11 * m_textScale), int(box.width() / 9), qRound(26 * m_textScale)));
    painter->setFont(font);
    const QRectF words = box.adjusted(12, icon ? box.height() * 0.7 : 12, -12, -12);
    painter->drawText(words, (icon ? Qt::AlignHCenter | Qt::AlignTop : Qt::AlignLeft | Qt::AlignBottom) | Qt::TextWordWrap, m_name);
}
