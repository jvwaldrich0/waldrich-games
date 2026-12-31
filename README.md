<div align="center">

<img src="data/icon.svg" alt="" width="96">

# Waldrich Games

**All your games in one window, whichever launcher they come from. For KDE Plasma 6, in dark and light glass.**

![KDE Plasma 6](https://img.shields.io/badge/KDE_Plasma-6-1D99F3?logo=kde&logoColor=white)
![Qt 6](https://img.shields.io/badge/Qt-6-41CD52?logo=qt&logoColor=white)
[![GPL-3.0-or-later](https://img.shields.io/badge/license-GPL--3.0--or--later-green)](LICENSE)

<img src="docs/dark.webp" alt="A grid of games with their covers, and the details of one beside it, in dark glass" width="860">
<img src="docs/light.webp" alt="The same games as a list, with the time played, the last day and the size, in light glass" width="860">

</div>

Made to sit next to [Vitro](https://github.com/jvwaldrich0/vitro). It works with any Plasma theme, and follows your colors and accent. The games in the pictures are invented, and so are their covers.

- **[One library](#one-library)**: Steam, Heroic, Lutris, Bottles, Flatpak, the applications menu, and what you add yourself. No account and no sign-in.
- **[Play](#play)**: the launcher starts the game its own way. This window steps aside and uses no processor and no graphics until the game ends.
- **[Time](#time)**: counted for every game, also for those that no launcher counts.
- **[Quiet](#quiet)**: hold back notices while a game runs. They come back when it ends, whatever ends it.
- **Your files stay yours**: nothing is ever written into the folders of a launcher, and nothing is deleted. Uninstalling is a question to the launcher.
- Search, favourites, hidden games, a grid or a list, all with the keyboard or a game controller.

## One library

| From | What is read |
|---|---|
| Steam | Every library folder, also on a disk that isn't there now; programs that you added to Steam. As a package, Flatpak or Snap |
| Heroic | Epic Games, GOG and Amazon |
| Lutris | What it has installed |
| Bottles | The programs in its library |
| Applications menu, Flatpak | What calls itself a game. An emulator is one entry; its games aren't looked for |
| You | Any program, with its options and its folder |

A game that several of them know is shown once. The list follows by itself when something is installed or removed.

Of each game you see the cover, the time, the last day, the size of the game, of its prefix and of its shaders, the version of Proton and the launch options. Its folder and its prefix are one click away. Proton and the launch options are changed in Steam, and there is a button that opens the right page there.

**Covers** come from the disk, where the launchers keep them. Those that are missing can be downloaded from the shop of the game, when you turn that on. The shop then knows your internet address and the number of the game, and nothing else. You can also choose a picture of your own.

## Play

The game is started by its launcher, or by systemd when it has none. Names and commands from launchers are never given to a shell.

When you start a game here, the window is minimized, closed or left as it is, as you like. Minimized, it comes back at the end of the game.

[MangoHud](https://github.com/flightlessmango/MangoHud) and [GameMode](https://github.com/FeralInteractive/gamemode) are used when you have them, and aren't needed.

## Time

A small service knows when a game begins and ends, also when you start it in its launcher. It asks nothing again and again: the kernel wakes it. It waits for the last process of the game, so launchers inside of launchers count right.

The time that the launcher counted and the time counted here are shown apart, because they are the same hours twice. Suspend isn't counted, a changed clock doesn't matter, and after a crash the time goes on.

## Quiet

*Hold notices* uses the do-not-disturb of Plasma, only while a game runs. Critical notices and the alarms of [Waldrich Clock](https://github.com/jvwaldrich0/waldrich-clock) come through, and what was held waits in the history. When you let the notices through in Plasma yourself, that counts until the game ends. It is off until you turn it on.

The screen stays on while a game runs, unless the game or something else sees to that already.

## What it leaves to others

- **Installing, updating, buying** and changing Proton stay in the launchers.
- **Deleting games, saves and prefixes**: only the launcher does that. Before you uninstall, the window reminds you of the saves.
- [Cartridges](https://codeberg.org/kramo/cartridges), the app that this one was compared with, also imports from itch, RetroArch and Legendary without Heroic, and gets covers from SteamGridDB. There is none of that here. What this one adds: the time played, sizes, holding notices, and lists that follow by themselves.
- Achievements, friends, and games for consoles.

## How fast, how light

| | 22 games | 500 | 5,000 |
|---|---|---|---|
| The window appears | 0.13 s | 0.13 s | 0.14 s |
| Reading the launchers | 4 ms | 8 ms | 50 ms |
| Memory of the window | 65 MB | 66 MB | 83 MB |
| after scrolling through | 67 MB | 98 MB | 112 MB |
| Memory of the service | 3 MB | 3 MB | 7 MB |

At rest, and while a game runs, both use no processor at all, and the minimized window draws nothing. Scrolling mostly keeps 60 pictures a second, also without a graphics card.

## Install

You need Qt 6.9 or later, KConfig 6, KWindowSystem 6, SQLite, libyaml, libevdev, systemd, CMake and a C++20 compiler. On Arch Linux:

```sh
sudo pacman -S --needed base-devel git cmake qt6-declarative qt6-svg qt6-tools kconfig kwindowsystem sqlite libyaml libevdev
git clone https://github.com/jvwaldrich0/waldrich-games
cd waldrich-games
./install.sh
```

It installs for your user only, in `~/.local`. `./install.sh --remove` takes it out, and leaves your times and your own entries. It doesn't become the default for anything, `steam:` links included.

```sh
waldrich-games                  # the window
waldrich-games --page recent    # or all, favourites, steam, gog, lutris...
systemctl --user status waldrich-games.service
```

[Waldrich Island](https://github.com/jvwaldrich0/waldrich-island) shows the game that runs and its time, starts the last ones, and can hold the notices. It isn't needed.

### In the search of the desktop

Plasma's search finds your games by name, but not the hidden ones, and starts them as this window does. So does what else follows the [protocol of Waldrich](https://github.com/jvwaldrich0/waldrich/blob/main/docs/protocol.md), which also gets the ones you played last. *System Settings → Search → Plasma Search* turns it off.

## Keyboard and controller

| Keys | Controller | |
|---|---|---|
| Arrows | Stick, cross | Go through the games |
| Just type, `Ctrl+F` | | Search |
| `Enter` | A | Details |
| `Ctrl+Enter` | Start | Play |
| `Ctrl+D` | Y | Favourite |
| `Menu`, `Shift+F10` | X | What can be done with the game |
| `Ctrl+PgUp`, `Ctrl+PgDown` | Shoulders | The list before, the next one |
| `Ctrl+1`, `Ctrl+2` | | Grid, list |
| `Ctrl+H` | | Hide |
| `Ctrl+N` | | Add a game |
| `Ctrl+,` | | Preferences |
| `F5` | | Read everything again |
| `Escape` | B | Close, back |

## Status

Early, and developed on one machine: Arch Linux, Plasma 6.7, Qt 6.12. **No real game was started with it yet**, on purpose: all of the tests ran in an invented home, with programs that stand in for the games and for Steam.

- Only Steam is installed on that machine. The files of Heroic, Lutris and Bottles were rebuilt from their public sources, so expect surprises there, and please tell.
- In a virtual machine with the real systemd: games that fork, launchers in launchers, the service killed in the middle of a game, suspend, a clock set forwards and back, and a game controller made by the kernel.
- With the notices of the real Plasma 6.7: held, critical ones shown, released at the end and when the service is killed.
- What reads the files of the launchers went through 45 million broken inputs with the sanitizers of the compiler. Pictures are decoded by a separate process that can reach neither your files nor the network.
- The files with the names and tokens of your Steam accounts are never opened.
- Checked on X11 and Wayland.
- Not known: games of Heroic's other shops, programs that you start in Bottles itself, and the size of workshop items.
- Not tried: a screen reader, a real controller, Snap.

The interface is in English, Portuguese and Spanish; the languages are in `i18n/`. To run the tests: `cmake --build build --target waldrich-gamesd tst_library tst_service tst_covers tst_window tst_look tst_answers && ctest --test-dir build`. `tst_answers` is there when KRunner is. They make a home and a bus of their own, and can't start a launcher that you have.

## License

[GPL-3.0-or-later](LICENSE). See [AUTHORS](AUTHORS).
