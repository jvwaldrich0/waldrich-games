#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the app and install it for the current user, or remove it.
# Nothing is written outside of the home directory, and nothing into the folders of Steam or another launcher.
# usage: install.sh [--remove]
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd); build=$here/build
prefix=$HOME/.local; data=${XDG_DATA_HOME:-$prefix/share}; id=lu.waldrich.Games
desktop=$data/applications/$id.desktop; icon=$data/icons/hicolor/scalable/apps/$id.svg
bus=$data/dbus-1/services; unit=$data/systemd/user/waldrich-games.service
search=$data/krunner/dbusplugins/$id.desktop

refresh() { # the menu and the icons, where these tools exist
    { update-desktop-database -q "$data/applications" || true; kbuildsycoca6 || true; } > /dev/null 2>&1
    if [[ -f $data/icons/hicolor/icon-theme.cache ]]; then gtk-update-icon-cache -qtf "$data/icons/hicolor" 2> /dev/null || true; fi
}

case ${1:-} in
--remove)
    systemctl --user disable --now waldrich-games.service 2> /dev/null || true
    rm -f "$prefix/bin/waldrich-games" "$prefix/bin/waldrich-gamesd" "$desktop" "$icon" "$bus/$id.service" "$bus/$id.Window.service" "$unit" "$search"
    systemctl --user daemon-reload 2> /dev/null || true
    refresh
    echo "Removed. The time you played, your covers and the games you added stay in $data/waldrich-games. Your games weren't touched."
    exit ;;
"") ;;
*)
    echo "usage: install.sh [--remove]" >&2
    exit 2 ;;
esac

cmake -S "$here" -B "$build" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$prefix" > /dev/null
cmake --build "$build" -j"${JOBS:-$(nproc)}" --target waldrich-games waldrich-gamesd > /dev/null
# install replaces the file instead of writing into it, so an open window goes on
install -Dm755 -t "$prefix/bin" "$build/waldrich-games" "$build/waldrich-gamesd"
install -Dm644 "$build/$id.desktop" "$desktop"
install -Dm644 -t "$bus" "$build/$id.service" "$build/$id.Window.service"
install -Dm644 "$build/waldrich-games.service" "$unit"
install -Dm644 "$here/data/icon.svg" "$icon"
install -Dm644 "$build/krunner/$id.desktop" "$search"
refresh
if systemctl --user daemon-reload 2> /dev/null; then
    systemctl --user enable -q waldrich-games.service
    systemctl --user restart waldrich-games.service # a game that runs meanwhile goes on being counted
fi # without systemd it is the bus that starts it
echo "Installed. It is in the applications menu as Games."
