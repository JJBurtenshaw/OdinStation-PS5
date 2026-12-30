<!-- OdinStation's README: the README.md of the OdinStation repository (release-station.sh copies it there; its paths
     are from the repository's root). -->
<p align="center">
  <img src="systems/odin/assets/logo.png" width="60%" alt="OdinStation for PlayStation 5" />
</p>

# OdinStation-PS5

**Sega Hikaru and Gaelco 3D arcade games on a jailbroken PS5**, by JJBurtenshaw.

OdinStation runs [Odin](https://github.com/Tovarichtch/Odin), Réda Chérif-Touil's emulator of the Sega Hikaru and
Gaelco 3D arcade boards, drawn with Vulkan and opening on a shelf of the games' title screens. The shelf is the
interface the Station apps share ([StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5), after
[SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by AngelXex), built into the app.

Based on [Odin](https://github.com/Tovarichtch/Odin) by Réda Chérif-Touil, and licensed like it under the
[GPL-3.0](LICENSE).

> **No games are included.** You need your own ROM sets of games you own.

<p align="center">
  <img src="docs/images/shelf.jpg" width="49%" alt="The game shelf, with Planet Harriers in front">
  <img src="docs/images/details.jpg" width="49%" alt="A game's details: Smashing Drive">
  <img src="docs/images/game-menu.jpg" width="49%" alt="The in-game menu in Brave Firefighters">
  <img src="docs/images/gameplay.jpg" width="49%" alt="Planet Harriers running on a PS5">
</p>

## The games

| Board | Games |
|---|---|
| **Sega Hikaru** | Air Trix, Brave Firefighters, NASCAR Arcade, Planet Harriers, Star Wars Racer Arcade, Virtual-On Force |
| **Gaelco 3D** | Radikal Bikers, Speed Up, Surf Planet, Football Power |
| **Gaelco PowerVR** | ATV Track, Gaelco Football, Smashing Drive |
| **Gaelco C82** | Rolling Extreme |

Each game's other versions (for example Speed Up 1.00 to 2.20, or Air Trix's original release) are in its version
menu on the shelf, with the USA version first where there is one.

## Highlights

- **Vulkan on the PS5**: the Hikaru and PowerVR boards are drawn on the GPU with Odin's Vulkan renderer through RADV
  (Mihawk-99's PS5 port of Mesa's AMD driver). The Gaelco 3D board draws its own picture. Output is 120 Hz with VRR,
  paced to each board's own frame rate.
- **Internal resolution** (Settings > Display, and for each game): the 3D at 2, 3 or 4 times the boards' resolution, up
  to 2560 x 1920. Automatic picks by the screen: 4x on 4K, 3x on 1440p, 2x on 1080p.
- **A shelf instead of a ROM list**: one entry per game with its versions in a version menu, title screens, details,
  the number of players, settings and translations.
- **DualSense controls**: every game's buttons named and described on the game menu's Buttons page, where each can be
  moved to another button for that game. Brave Firefighters' hose is aimed with the motion sensor (L3 re-centres
  it), each player's with their own controller, R1/L1 shift the gear levers of NASCAR Arcade and Speed Up, Virtual-On Force uses both sticks, and the football
  games kick the ball with the right stick.
- **Enable Test Menu** (game menu, off for every game at first): D-pad up presses the board's TEST button and D-pad
  down its SERVICE button, for the operator menus.
- **Screenshots**: the game menu's Screenshot keeps the game's picture as its title screen on the shelf, as its picture
  in Details, or as a file.
- **Force feedback** on the DualSense's motors: Brave Firefighters' nozzle, the wheel motors of NASCAR Arcade, Speed Up,
  ATV Track, Smashing Drive and Rolling Extreme, the seat and platform motors, and Star Wars Racer's seat
  (Settings > Controls > Vibration).
- **A Logitech G29 racing wheel**, with force feedback, in the games driven with one ([Racing wheel](#racing-wheel)).
- **Settings kept**: the operator settings the boards keep in their EEPROM (difficulty, coinage, high scores) are
  saved for each game.

## Also in the app

- **Games on NFS shares**, listed beside the console's own, with a progress bar while a game is copied from the share,
  as well as folders of your own on the console or a USB drive.
- **Themes**: Asgard, Graphite, Neon Arcade, Sunset, Midnight (true black for OLED screens) and Silver.
- **Trigger effects**: R2 and L2 firm up like pedals in the racing games, or give one feel in every game
  (Settings > Controls > Trigger effects).
- **Button help**: as each game starts, its buttons show at the bottom left for a few seconds (Settings > Controls > Help when a game
  starts).
- **Updates**: OdinStation finds its new releases here as it starts, and Settings > About installs them (from 1.1.0 on).
- **Reset and Quit to shelf ask first**: press Cross to go ahead, so a stray press loses nothing.

## What you need

- **A jailbroken PS5** with [etaHEN](https://github.com/etaHEN/etaHEN) or kstuff loaded.
- **[ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus)**, loaded at every boot: it puts OdinStation on the
  home screen from `/data/homebrew/PPSA98649/`.
- **An FTP client**, such as etaHEN's FTP server on port 2121 with FileZilla.
- **Your own ROM sets**, MAME's sets of the same names as Odin's game list.

> **No ROMs or game pictures are included with OdinStation-PS5, and none will be provided.**

## Getting started

1. **Download** `OdinStation-PS5-v<version>.zip` from the [latest release](../../releases/latest) and extract it: it
   holds the `PPSA98649` folder.
2. **Install the app**: copy the `PPSA98649` folder to `/data/homebrew/` over FTP, then set its permissions to `777`
   (in FileZilla: right-click the folder → *File permissions* → `777`, recurse into subdirectories). Without this, the
   PS5 says *"Can't start the game or app"* (CE-107750-0).
3. **Restart ShadowMountPlus** (or the console). OdinStation appears on the home screen.
4. **Start OdinStation once.** It creates its folders in `/data/OdinStation/`.
5. **Add your ROM sets** to `/data/OdinStation/games/`, zipped and named as MAME names them:
   ```text
   /data/OdinStation/games/airtrix.zip
   /data/OdinStation/games/radikalb.zip
   ```
   The Hikaru games also need the board's shared sets, `hikaru.zip` and `mie.zip`, in the same folder (or in
   `/data/OdinStation/bios/`). The Gaelco 3D games need `tms320c31.zip` when their own set doesn't hold `c31boot.bin`.
6. **Restart OdinStation.** The shelf opens with your games. A game missing a file says which one.

### Folders

```text
/data/homebrew/PPSA98649/     the app
/data/OdinStation/
├── games/                    your ROM sets
├── bios/                     shared sets (hikaru.zip, mie.zip...), if not in games/
├── saves/                    each game's kept settings and buttons, and the shaders it has built
├── screenshots/              pictures saved from the game menu
├── covers/, art/             title screens and Details pictures of your own
├── cache/                    games copied from NFS shares while they play
└── logs/                     the logs (send them with bug reports)
```

Air Trix's board needs calibrating once before it turns: turn on Enable Test Menu in the game menu, press D-pad
up, and run the board's setting in GAME TEST MODE, taking each stick to both ends. The game keeps it.

The first time a Hikaru game reaches a new stage, the GPU builds that stage's shaders, which can stutter for a moment.
They're kept in `saves/odin-shaders/`, so the next time is smooth.

## Controls

| Pad | Cabinet |
|---|---|
| Touchpad | Coin |
| Options | Start |
| Left stick | Handlebar, wheel, board or stick |
| Right stick | The second stick (Virtual-On Force), the board's spin (Air Trix), the ball (the football games) |
| R2 / L2 | Accelerator / brake |
| Cross, Circle, Square, Triangle, L1, R1 | The game's buttons, named on the game menu's Buttons page |
| L3 + R3, held | The game menu (Settings > Controls changes it) |

### Racing wheel

A **Logitech G29**, its switch on **PS4** or **PS5**, is player 1's controller in NASCAR Arcade, ATV Track, Smashing Drive, Radikal
Bikers, Speed Up, Rolling Extreme and Surf Planet. Plug it in and let it finish turning before you start a game. The
DualSense still works: its stick, pushed past a quarter, steers in the wheel's place, and the further pressed of a pedal
and its trigger counts. Star Wars Racer and the other games leave the wheel alone.

| Wheel | Cabinet |
|---|---|
| Wheel | Steering wheel or handlebar |
| Gas / brake pedal | R2 / L2: accelerator and brake (Rolling Extreme: the right and left brakes) |
| Right / left paddle | R1 / L1: gear up and down, ATV Track's brake levers, Rolling Extreme's smashes |
| Red dial, pressed (Enter) | Coin |
| Red dial, turned | Force feedback, 5 % a click |
| Options, Cross, Circle, Square, Triangle, L2, R2, D-pad | As on the DualSense |
| L3 + R3, held | The game menu |

**Force feedback** comes from the game's own wheel motor in NASCAR Arcade, Speed Up, ATV Track, Smashing Drive and Rolling
Extreme; the other two have none, and a light spring centres the wheel. The wheel's rev lights flash for a second when it
is ready. Settings > Controls > Racing wheel sets the rotation (270 degrees at first), the force (70 %) and its direction,
or turns the wheel off. Turning the red dial during a game changes the force too: it shows on screen and on the rev
lights, and is kept for next time.

The wheel's D-pad and buttons also work the shelf, the settings and the game menu: Cross confirms, Circle goes back. Don't run the WheelPad payload at the same time: it takes the wheel over.

## Logs

The logs are in `/data/OdinStation/logs/`: `OdinStation.log` for the last run and `OdinStation.old.log` for the one
before. To fetch them over etaHEN's FTP server (replace the address with your PS5's):

```bash
for f in OdinStation.log OdinStation.old.log; do curl -sS --fail -o "$f" "ftp://192.168.1.10:2121/data/OdinStation/logs/$f"; done
```

## Building

This repository is StubStation-PS5's source with one more system, `odin`, as every Station app is
([`docs/STATION.md`](docs/STATION.md)).

```bash
git submodule update --init --depth 1 third_party/odin third_party/rcheevos third_party/swanstation
git -C third_party/odin submodule update --init --depth 1 3rdparty/jansson
gh auth login                    # the build downloads the PS5's Vulkan driver with gh
make SYSTEM=odin                 # dist/PPSA98649/ and dist/OdinStation-PS5-v<version>.zip
```

- `tools/build-odin.sh` builds Odin and the core (`cores/odin/odin_libretro.cpp`) with the PS5's clang for Zen 2,
  packs them into `build/odin-ps5/libodin.a` with only `odin_retro_*` exported, and copies Odin's game list into the
  app's assets.
- `tools/test-odin.sh` builds the same core for the PC and checks it, without a game or with one:
  `tools/test-odin.sh ~/roms radikalb 1800` runs 30 s and writes the last frame to `build/odin-pc/radikalb.ppm`.
- `make SYSTEM=odin BETA=N` builds a beta, `X.Y.Z-betaN`.

## Not done yet

- The cabinet link in games other than Speed Up (Settings > Controls > Split screen).
- The cabinets' volume buttons are left off on purpose.

## Credits and licences

- [Odin](https://github.com/Tovarichtch/Odin) by Réda Chérif-Touil, GPL-3.0-or-later (`third_party/odin`).
- The Station interface: [SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by AngelXex, reworked by
  JJBurtenshaw as [StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5).
- RADV (Mesa's Vulkan driver for AMD GPUs), ported to the PS5 by Mihawk-99.
- Everything else, with its licence: [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and
  `systems/odin/THIRD-PARTY.txt`.

OdinStation is GPL-3.0-or-later. It plays no games by itself: use your own dumps of arcade boards you own.
