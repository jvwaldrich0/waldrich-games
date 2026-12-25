// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Pictures come from launchers and from the network, and a decoder can have a hole. So it runs in a process that can only read
// what the system is made of, and can't reach a file of the person, the network or another process.
bool confine();
