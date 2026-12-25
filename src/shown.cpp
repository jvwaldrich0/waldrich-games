// SPDX-License-Identifier: GPL-3.0-or-later
#include "shown.h"

void Shown::set(const QStringList &keys)
{
    const int before = count(), after = int(keys.size());
    if (after < before) {
        beginRemoveRows({}, after, before - 1);
        m_keys = keys;
        endRemoveRows();
    } else if (after > before) {
        beginInsertRows({}, before, after - 1);
        m_keys = keys;
        endInsertRows();
    } else {
        m_keys = keys;
    }
    if (const int common = qMin(before, after))
        Q_EMIT dataChanged(index(0), index(common - 1));
    Q_EMIT counted();
}
