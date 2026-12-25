// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QAbstractListModel>
#include <QStringList>
#include <QtQmlIntegration/qqmlintegration.h>
#include <functional>

// The games that are seen now, by their keys. The cards stay where they are and change what they say, so only those on the
// screen cost something.
class Shown : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("made by Desk")
    Q_PROPERTY(int count READ count NOTIFY counted)

public:
    explicit Shown(std::function<QVariantMap(const QString &)> item, QObject *parent)
        : QAbstractListModel(parent)
        , m_item(std::move(item))
    {
    }
    int count() const { return int(m_keys.size()); }
    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex &index, int role) const override { return role == Qt::UserRole && index.isValid() ? QVariant(m_item(m_keys.value(index.row()))) : QVariant(); }
    QHash<int, QByteArray> roleNames() const override { return {{Qt::UserRole, "item"}}; }
    void set(const QStringList &keys);
    Q_INVOKABLE int find(const QString &key) const { return int(m_keys.indexOf(key)); }
    Q_INVOKABLE QString key(int row) const { return m_keys.value(row); }

Q_SIGNALS:
    void counted();

private:
    std::function<QVariantMap(const QString &)> m_item;
    QStringList m_keys;
};
