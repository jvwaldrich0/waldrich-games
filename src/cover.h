// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "desk.h"

#include <QIcon>
#include <QPointer>
#include <QQuickPaintedItem>

// The cover of a game, with round corners. Without one it gets a color and its name, or the icon of the program.
class Cover : public QQuickPaintedItem
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(Desk *desk MEMBER m_desk NOTIFY changed REQUIRED)
    Q_PROPERTY(QString key MEMBER m_key NOTIFY changed)
    Q_PROPERTY(int stamp MEMBER m_stamp NOTIFY changed) // another one when the cover is another one
    Q_PROPERTY(qreal radius MEMBER m_radius NOTIFY changed)
    Q_PROPERTY(qreal textScale MEMBER m_textScale NOTIFY textScaleChanged) // of the name in it
    Q_PROPERTY(bool small MEMBER m_small NOTIFY changed) // no name in it
    Q_PROPERTY(bool found READ found NOTIFY answered)

public:
    explicit Cover(QQuickItem *parent = nullptr);
    ~Cover() override;
    void paint(QPainter *painter) override;
    bool found() const { return !m_image.isNull(); }

Q_SIGNALS:
    void changed();
    void textScaleChanged();
    void answered();

protected:
    void componentComplete() override;
    void geometryChange(const QRectF &now, const QRectF &was) override;

private:
    void ask();

    QPointer<Desk> m_desk;
    QString m_key, m_asked, m_name;
    int m_stamp = 0;
    qreal m_radius = 12, m_textScale = 1;
    bool m_small = false;
    quint64 m_job = 0;
    QImage m_image;
    QIcon m_icon;
};
