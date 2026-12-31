// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "answers.h"

#include <QCoreApplication>

class Keeper;

// The games for the search of the desktop, all but the hidden ones: those played last come first.
class Finder : public Source
{
    Q_DECLARE_TR_FUNCTIONS(Finder)

public:
    explicit Finder(Keeper *keeper)
        : m_keeper(keeper)
    {
    }
    QList<Found> match(const QString &words, int most) const override;
    QList<Found> recent(int most) const override;
    void run(const QString &id, const QString &action, const QString &token) override;

private:
    Keeper *const m_keeper;
};
