// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "library.h"

// Starts a program as the desktop does: systemd runs it in a group of its own. So it goes on when Waldrich Games is closed, and
// its end is known. The words of the command go to the kernel as they are: there is no shell in between.
namespace Start
{
QString unit(const Game &game, const QString &what); // the name of the group
QStringList words(const Game &game, const QString &what, bool overlay); // with a terminal or MangoHud around it, or nothing
bool run(const Game &game, const QString &what, bool overlay, const QString &token); // token: lets it come to the front
bool has(const QString &program);
}
