<!-- StubStation's README: the README.md of the StubStation repository (release-station.sh copies it there; its paths
     are from the repository's root). tools/new-station.py starts a new system's README from it. -->
<p align="center"><img src="systems/stub/art/station-logo.png" width="240" alt="StubStation logo"></p>

# StubStation-PS5

**The Station starter kit for jailbroken PS5**, by JJBurtenshaw: the interface of
[YmirStation](https://github.com/JJBurtenshaw/YmirStation-PS5) and
[TurboStation](https://github.com/JJBurtenshaw/TurboStation-PS5), with a small built-in test core in place of an
emulator. It runs on a PS5 from end to end (the shelf, starting a game, the game menu, save states, saves, settings),
so a new system starts from something that works, and the emulator is the one thing left to plug in.

The interface is [SwanStationPS5](https://github.com/darkxex/SwanStationPS5)'s, by AngelXex, as the Station apps
share it: each app is a profile of the same code, chosen when building (`make SYSTEM=saturn`, `pce`, `stub`...).

## What's in it

- **The test core** (`src/core/stub_core.c`): a libretro core in a few hundred lines. A "game" is any `.stub` file
  (`systems/stub/test-games/` has seventeen); it draws colour bars, every player's buttons lit as they're pressed and a
  square moved by the D-pad, plays a tone while Cross is held, and counts Circle presses in its save RAM. Each part
  checks one path of the app: video, the four pads, sound, save states (move the square, save, move it, load) and
  saves (the Saves screen lists the `.sav` it writes).
- **Frame pacing tests** (the Frame Pacing games, 50 to 120 Hz): a line `fps=<rate>` in a `.stub` file runs it at that
  rate, with a bar sweeping at a steady speed and eight boxes lit one a frame, to see 120 Hz and VRR at work (57.5 Hz is
  smooth only with VRR).
- **A profile** (`src/profiles/stub.h`): the app's name, title ID, data folder and version, and the switches that say
  what kind of system it is (cartridge files, no serials, `.sav` saves, jewel cases only, its art folders).
- **Its settings rows** (`src/ui/settings_stub.inc`): SwanStationPS5's PlayStation rows taken out, and where a new
  system's go.
- **Three kinds of case**: CD jewel cases, tall cases (as North American Saturn games came in) and DVD cases (Amaray
  keep cases, opening like a book on the CD's hub), chosen in the profile; StubStation shows all three at once
  (Settings > Library > Case style: By cover, the test games' covers deciding) or one kind at a time.
- **The other apps' cartridge cases**, for their test games (by name, `tools/make-stub-test-games.py`): MegaStation's
  black snap case with a Mega Drive or a 32X cartridge coming out (Snap Case Test, 32X Snap Case Test), and
  CycleStation's cardboard box with a Super Nintendo or a Super Famicom cartridge rising out (Cardboard Box Test, USA
  and Japan).
- **Placeholder art** (`tools/make-station-art.py`): a logo, the home screen icon and background, the no-cover picture
  and the case's printing, in the app's accent colour, until its own art comes.
- **`tools/new-station.py`**: a new system in one command, building at once with the test core.
- **[`docs/STATION.md`](docs/STATION.md)**: the guide, from `new-station.py` to a working emulator.

## What you need

- **A jailbroken PS5** with [etaHEN](https://github.com/etaHEN/etaHEN) and kstuff loaded.
- **[ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus)**, loaded at every boot: it puts StubStation on the
  home screen from `/data/homebrew/PPSA98644/`.
- **An FTP client**, such as etaHEN's FTP server on port 2121 with FileZilla.
- **Linux or WSL (Ubuntu 24.04)** to build it.

## BIOS files

None: StubStation's test core needs no BIOS. A new system built from it lists its own here, as each Station app does
(required and optional files, their sizes and their known checksums), and finds them by their checksums, not their
names (see the Sega CD, Saturn, PC Engine and SNES tables in `src/core/host.c`).

## Getting started

1. **Build it** (see *Building from source*): `make SYSTEM=stub` makes `dist/PPSA98644/` and
   `dist/StubStation-PS5-v<version>.zip`.
2. **Install the app**: copy the `PPSA98644` folder to `/data/homebrew/` over FTP, then set its permissions to `777`
   (in FileZilla: right-click the folder → *File permissions* → `777`, recurse into subdirectories).
3. **Restart ShadowMountPlus** (or the console), and start StubStation once: it creates `/data/StubStation/`.
4. **Copy the test games** from `systems/stub/test-games/` to `/data/StubStation/games/` (the `.png` files too: they
   are three of the games' covers), and restart StubStation. Seven cases appear on the shelf: *Jewel Case Test*, *Tall
   Case Test* and *DVD Case Test* in the three kinds of case (Settings > Library > Case style: By cover), the others
   in no-cover jewel cases.
5. **Start one**, and try each part: the buttons, the D-pad, Cross for sound, Circle for a save, the game menu's save
   states, the shelf's Saves screen.

### Folders

```text
/data/homebrew/PPSA98644/     the app
/data/StubStation/
├── games/                    the games: .stub files
├── saves/                    each game's save RAM: <game file's name>.sav
├── saves-export/             saves exported from the Saves screen (.sav)
├── import/                   .sav saves to import
├── states/                   save states
├── covers/                   your own cover images
├── logs/                     the session log
└── StubStation.ini           settings
```

## Controls (the test core)

| DualSense | Test core |
|---|---|
| D-pad | moves the square |
| Cross | a tone, higher with the square higher |
| Circle | adds one to the save counter (in the save RAM) |
| every button | lights its box, for each player |

**During a game**, hold the touchpad and press: R2 fast forward, Square screenshot, Triangle start/pause the timer, Circle
reset it. The game menu (save states, settings) opens with the buttons chosen in Settings > Controls > Game menu:
touchpad + R3, L3 + R3 or Options + touchpad.

## Making a new system

```bash
python3 tools/new-station.py md MegaStation PPSA98645 --accent '#e03a3a'
make SYSTEM=md                       # MegaStation, with the test core
```

Then follow [`docs/STATION.md`](docs/STATION.md): the game files it opens, its art folders, its settings, and its
emulator, a libretro core built into the app (`tools/build-geargrafx.sh` is the example to copy).

## Building from source

On Linux or WSL (Ubuntu 24.04):

```bash
sudo apt install clang-18 lld-18 llvm-18 make ninja-build ccache pkg-config python3 python3-venv tar unzip wget curl cmake
git clone <this repository> StubStation && cd StubStation
git submodule update --init --recursive third_party/rcheevos
git submodule update --init third_party/swanstation      # its libretro headers
SYSTEM=stub make                                         # -> dist/PPSA98644/, its zip, and StubStation-PS5-v<version>.zip
```

No emulator is downloaded: the test core is part of the app. The same tree builds YmirStation (`SYSTEM=saturn make`, with
[Ymir](https://github.com/ymir-emu/Ymir) in `YMIR_SOURCE`) and TurboStation (`SYSTEM=pce make`, with
[Geargrafx](https://github.com/drhelius/Geargrafx) in `GEARGRAFX_SOURCE`).

## Credits

- **StubStation-PS5**: JJBurtenshaw.
- **[SwanStationPS5](https://github.com/darkxex/SwanStationPS5)**, the interface: AngelXex.
- Everything else, with its licence: [`systems/stub/THIRD-PARTY.txt`](systems/stub/THIRD-PARTY.txt).

**Made with AI.** The Station apps' changes to SwanStationPS5 were written with Anthropic's Claude, directed and tested
on a PS5 by JJBurtenshaw.

## Legal

StubStation is free software under the GNU General Public License v3 or later ([`LICENSE`](LICENSE)), as is
SwanStationPS5. It is not affiliated with Sony. PlayStation and PS5 are trademarks of Sony Interactive Entertainment.
