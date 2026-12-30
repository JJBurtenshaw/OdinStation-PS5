<!-- NaomiStation's README: the README.md of the NaomiStation repository (release-station.sh copies it there; its paths
     are from the repository's root). tools/new-station.py starts a new system's README from it. -->
<p align="center">
  <img src="systems/naomi/assets/logo.png" width="60%" alt="NaomiStation for PlayStation 5" />
</p>

# NaomiStation-PS5

**Sega Naomi, Naomi 2 and Atomiswave arcade games on a jailbroken PS5**, by JJBurtenshaw.

NaomiStation runs [Flycast](https://github.com/flyinghead/flycast), flyinghead's emulator of the Sega Naomi, Naomi 2
and Sammy Atomiswave arcade boards, drawn with Vulkan and opening on a shelf of the games' title screens. The shelf is
the interface the Station apps share ([StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5), after
[SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by AngelXex), built into the app.

Based on [Flycast](https://github.com/flyinghead/flycast) by flyinghead and its contributors (GPL-2.0-or-later), and
licensed under the [GPL-3.0](LICENSE).

> **No games are included.** You need your own BIOS files and ROM sets of games you own.

## The games

| Board | Games, among others |
|---|---|
| **Sega Naomi** | Crazy Taxi, Ikaruga, Marvel Vs. Capcom 2, Capcom Vs. SNK 2, Guilty Gear XX, Monkey Ball, Power Stone 2, Virtua Tennis, The House of the Dead 2, The Typing of the Dead |
| **Sega Naomi 2** | Virtua Fighter 4, Initial D Arcade Stage, Beach Spikers, The King of Route 66, Virtua Striker 3, Wild Riders |
| **Sammy Atomiswave** | Metal Slug 6, The King of Fighters XI, Dolphin Blue, Samurai Spirits Tenkaichi Kenkakuden, Sega Clay Challenge |
| **Sega System SP** | Love and Berry, Dinosaur King, Tetris Giant (on the shelf with the Naomi games) |

Cartridge and GD-ROM games both run. Each game's other sets (its regions and revisions, `cvs2mf.zip` beside
`cvs2.zip`) are one game on the shelf, in a version menu as it starts. The whole list is in
[`src/core/naomi_games.inc`](src/core/naomi_games.inc).

## Highlights

- **Vulkan on the PS5**: Flycast's Vulkan renderer draws on the GPU through RADV (Mihawk-99's PS5 port of Mesa's AMD
  driver), each game paced by its own clock.
- **Internal resolution** (Settings > Graphics, and for each game): from the boards' own 640 x 480 up to 1920 x 1440.
  Automatic picks 2x for the 2D games, to keep their sprites clean, and 1440 x 1080 for the 3D ones.
- **A shelf instead of a ROM list**: one entry per game with its versions in a version menu, title screens, details,
  settings and translations, with pills for its system, what it came on and how many play at once. A tab for each system.
- **Pictures found for you**: libretro-thumbnails first, then ArcadeDB, then an art pack of your own.
- **DualSense controls**: every game's buttons named on the game menu's Buttons page, where each can be moved to
  another button for that game.
- **Up to four players**, and light gun games aimed by tilting the controller.
- **A Logitech G29 steering wheel** in the driving games, with its pedals, paddles and force feedback.
- **Samba de Amigo with a DualSense in each hand**: tilt for the height, shake to play.
- **A help panel** as a game starts, with its cabinet's controls (Settings > Controls).
- **Crackin' DJ's turntables** on the sticks and its fader on the triggers.
- **USB keyboard** for The Typing of the Dead, Lupin the Typing and La Keyboard, and The Typing of the Dead
  [in English](#the-typing-of-the-dead-in-english).
- **Enable Test Menu** (game menu, off for every game at first): D-pad up presses the board's Test button and D-pad
  down its Service button, for the operator menus.
- **Screenshots**: the game menu's Screenshot keeps the game's picture as its title screen on the shelf, as its picture
  in Details, or as a file.

## Also in the app

- **Games on NFS shares**, listed beside the console's own, with a progress bar while a game loads, as well as folders
  of your own on the console or a USB drive. A MAME ROMs folder [works as it is](#a-whole-mame-roms-folder).
- **Themes**: Naomi Orange (the default, over a galaxy), Naomi 2, Atomiswave, GD-ROM, Midnight (true black for OLED
  screens) and Cabinet. Your own themes can go in `/data/NaomiStation/themes/`.
- **Adaptive triggers**: R2 clicks like a gun's trigger in the light gun games, and L2 and R2 firm up like pedals in
  the driving games.
- **Vertical games** (Ikaruga, for one) are turned upright by the app.
- **A clean start for each game**: leaving a game starts the app again, so the next game always has all the memory
  Flycast needs.
- **Reset and Quit to shelf ask first**: press Cross to go ahead, so a stray press loses nothing.

## What you need

- **A jailbroken PS5** with [etaHEN](https://github.com/etaHEN/etaHEN) and kstuff loaded.
- **[ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus)**, loaded at every boot: it puts NaomiStation on the
  home screen from `/data/homebrew/PPSA98661/`.
- **An FTP client**, such as etaHEN's FTP server on port 2121 with FileZilla.
- **Your own BIOS files and ROM sets**, MAME's sets of the same names (Flycast's are the same files).

> **No BIOS files, ROMs or game pictures are included with NaomiStation-PS5, and none will be provided.**

## Getting started

1. **Download** `NaomiStation-PS5-v<version>.zip` from the [latest release](../../releases/latest) and extract it: it
   holds the `PPSA98661` folder.
2. **Install the app**: copy the `PPSA98661` folder to `/data/homebrew/` over FTP, then set its permissions to `777`
   (in FileZilla: right-click the folder → *File permissions* → `777`, recurse into subdirectories). Without this, the
   PS5 says *"Can't start the game or app"* (CE-107750-0).
3. **Restart ShadowMountPlus** (or the console). NaomiStation appears on the home screen.
4. **Start NaomiStation once.** It creates its folders in `/data/NaomiStation/`.
5. **Add your BIOS files** to `/data/NaomiStation/bios/`, still zipped (see [BIOS files](#bios-files)).
6. **Add your ROM sets** to `/data/NaomiStation/games/`, zipped and named as MAME names them. A GD-ROM game also has
   its `.chd` disc, in a folder named after the zip:
   ```text
   /data/NaomiStation/games/
   ├── dolphin.zip            Dolphin Blue (Atomiswave, a cartridge)
   ├── ikaruga.zip            Ikaruga (Naomi GD-ROM): the zip...
   └── ikaruga/
       └── gdl-0010.chd       ...and its disc
   ```
   Some System SP games (Love and Berry's collections, Dinosaur King) come with a `.chd` of their CompactFlash card,
   kept the same way.
7. **Restart NaomiStation.** The shelf opens with your games. Start one, press the touchpad to insert a coin, and press
   Options to start.

### BIOS files

| File | For |
|---|---|
| `naomi.zip` | Naomi cartridge and GD-ROM games |
| `naomi2.zip` | Naomi 2 games |
| `awbios.zip` | Atomiswave games |
| `hod2bios.zip` | The House of the Dead 2 |
| `airlbios.zip` | Airline Pilots |
| `segasp.zip` | System SP games (Love and Berry, Dinosaur King, Tetris Giant...) |

They can also be on an NFS share with the games: in the games' folder, in a `bios` folder inside it, or in a `bios`
folder beside it (`/naomi/games` and `/naomi/bios`, say). The shelf leaves BIOS zips out.

### Folders

```text
/data/homebrew/PPSA98661/     the app
/data/NaomiStation/
├── games/                    your ROM sets (and GD-ROM folders)
├── bios/                     naomi.zip, naomi2.zip, awbios.zip...
├── saves/                    each game's settings and high scores (Flycast's NVRAM and EEPROM)
├── states/                   save states
├── screenshots/              pictures saved from the game menu
├── covers/, art/             title screens and Details pictures, yours and the downloaded ones
├── artwork/                  an art pack (titles/, snap/), if you have one
├── themes/                   your own themes
├── cache/                    the last game copied from an NFS share
├── logs/                     the logs (send them with bug reports)
└── NaomiStation.ini          settings
```

### A whole MAME ROMs folder

NaomiStation can use MAME's own folders as they are: add two NFS shares, the ROMs folder and the CHDs folder beside it
(`nfs://nas/games/mame/roms` and `nfs://nas/games/mame/chds`). The shelf shows only the Naomi, Naomi 2 and Atomiswave
sets (and finds the BIOS sets among them), and a GD-ROM game's disc is looked for in `chds/<set>/` too.

## The Typing of the Dead in English

The arcade game was only released in Japanese. A fan translation, made for NaomiStation, puts it in English: the words,
phrases and boss quizzes, the menus, missions, item cards and results, and a US keyboard layout. Most of the English
comes from the US Dreamcast version, and the arcade-only screens are newly translated.

The patcher, `totde-patcher.zip`, is with the app on the
[Releases page](https://github.com/JJBurtenshaw/NaomiStation-PS5/releases). It makes the English game, `totde.zip`, from
your own files. It has no game files in it and leaves your originals as they are. You need:

- **`totd.zip`**: the Japanese arcade game, Rev A (the set with `epr-23021a.ic22`), not `totdo.zip`.
- **The US Dreamcast disc** of The Typing of the Dead (MK-51144), as a `.chd`, or as a `.gdi` with its track files.

**On Windows** (nothing to install):

1. Unzip `totde-patcher.zip`.
2. Put `totd.zip` and the disc in the `totde-patcher` folder, next to `Make totde.bat`.
3. Double-click `Make totde.bat`. In a minute or two it makes `totde.zip` there.

**On Linux or a Mac**, with Python 3.10 or newer:

```sh
pip install numpy pillow
sh totde-patcher/totde.sh totd.zip disc.chd     # or disc.gdi; makes totde.zip beside totd.zip
```

**To play it**, copy `totde.zip` to `/data/NaomiStation/games/`, keeping its name, and plug in a USB keyboard. With
`totd.zip` there too, the shelf shows one game and asks which version to play as it starts, with *English translation*
first. `totde.zip` also works without `totd.zip`.

The arcade game can't read a few keys (`"`, `&`, `/`, `(`, `)`, `:` and `*`), so the phrases with them are slightly
changed. The staff's names in the credits are still in Japanese too, beside the English ones.

## Pictures on the shelf

Each game shows its title screen. The shelf looks for it in this order:

1. A picture you picked in Details with Square.
2. `media/screenshottitle/<set>.png` (or `media/screenshot/`) beside the games, as
   [Skraper](https://www.skraper.net/) saves it.
3. libretro-thumbnails, then ArcadeDB, while Settings > Library > Download missing covers is on. A picture that is
   nearly one colour (a blank frame or a BIOS error screen) isn't used.
4. An art pack.

Details shows a gameplay picture found the same way. A game with no picture anywhere gets a poster with its name, maker
and year.

**Art packs.** For games neither source has (many medal, card and network games), put an art pack in MAME's layout,
such as progettoSNAPS's, in `/data/NaomiStation/artwork/`, in `NaomiStation/artwork/` on a USB drive, or in
`artwork/` at the top of a drive:

```text
artwork/
├── titles/<set>.png     title screens (also Named_Titles/)
└── snap/<set>.png       gameplay pictures (also snaps/, Named_Snaps/)
```

They are used after the downloads, and even with downloads off.

**Choosing and clearing pictures.** In Details, Square opens the picture menu: the game's pictures beside it, its title
screen and gameplay picture kept on the console, and the screenshots you saved. Triangle, pressed twice, deletes a
picture kept on the console (never one on a share or a drive); on Automatic, it clears the game's downloaded pictures,
so they are fetched again.

## Controls

Each game's buttons are named on the game menu's Buttons page, and can be moved for each game.

| DualSense | Arcade |
|---|---|
| Touchpad press (alone) | insert a coin |
| Options | Start |
| D-pad, left stick | joystick, wheel |
| Cross, Circle, Square, Triangle | buttons 1 to 4 |
| R1, L1, R2, L2 | buttons 5 to 8 |
| Left stick | a trackball or dial (Dynamic Golf, Shootout Pool, Kick '4' Cash), as far as it is pushed |
| Left stick up / down, right stick up / down | Crackin' DJ's left and right turntables |
| L1 / R1 | gear down / up in the driving games (L1 reverse, R1 drive in Crazy Taxi) |
| L2 / R2 | Crackin' DJ's fader: L2 slides it left, R2 right, as far as each is pressed |
| D-pad up, with **Enable Test Menu** on | the board's Test button |
| D-pad down, with **Enable Test Menu** on | the board's Service button |
| Touchpad + R2 | fast forward |
| Touchpad + Square | screenshot |
| L3 + R3, held | the game menu (Settings > Controls changes it) |

**The game menu**: save states, Enable Test Menu, buttons, screenshot, settings, reset and quit to shelf.

**Light gun and touchscreen games** (Confidential Mission, The House of the Dead 2, Manic Panic Ghosts...) are aimed by
tilting the controller, player 2's with the second controller:

| DualSense | Light gun |
|---|---|
| Tilt | aim |
| R2 | fire, or touch the screen |
| L2, Square | shoot off the screen, to reload |
| L3 | re-centre the aim |
| Cross, Circle, Triangle | the gun's other buttons |

Settings > Controls > Light gun turns the aiming off, or on for any game; the crosshair's rows are under it. Touchpad for
touchscreen games: touch the touchpad where you want to touch the screen instead.
When shots land beside the crosshair in an Atomiswave gun game, Move shots left or right corrects it, for each game.

**Gun Survivor 2 Biohazard Code: Veronica** has one mounted gun, slid to walk and turned to look, on the two sticks:

| DualSense | Mounted gun |
|---|---|
| Left stick | walk forwards and back, sidestep |
| Right stick left / right | turn |
| R2 | trigger |
| L2, Cross | the gun's button: change weapon, pick up an item |
| Options, Cross | start |

The arcade game for two players was two linked cabinets; here it is for one. The new layout hasn't been tried on a console yet.

**Adaptive triggers** (Settings > Controls): on, R2 clicks like a gun's trigger in the light gun games, and L2 and R2
firm up like a brake and a gas pedal in the driving games. Off, they always move freely.

**A Logitech G29 steering wheel** works in the driving games (Crazy Taxi, Initial D, 18 Wheeler, King of Route 66...),
next to player 1's controller. Plug it into the PS5, its switch on PS5 or PS4, and press each pedal once.

| G29 | Arcade |
|---|---|
| Wheel | steering |
| Right, middle pedal | gas, brake |
| Paddles | the gears, or the game's other lever or buttons |
| Options | start |
| Enter (the red dial pressed) | insert coin |
| The red dial turned | force feedback strength, 5 % a click |
| Its other buttons | the same as the controller's |

L3 + R3 on the wheel opens the game menu, and its D-pad, Cross and Circle work the shelf, the settings and the menus.
Settings > Controls has its steering range (270° at first, like a cabinet's), its force feedback's strength (70 % at
first) and a reverse for it. Force feedback is what the cabinet's own drive board asked for, so a game whose cabinet
had none, or whose board Flycast doesn't emulate, only gets a light pull to the middle. It hasn't been tried in
NaomiStation on a console yet: the wheel's rev lights flash for a second when the app can reach it, and the session
log says why when it can't.

**Samba de Amigo with a controller in each hand.** With two controllers connected (four for two players), each is a
maraca. Hold it with its back in your palm, the sticks and buttons facing down:

| DualSense | Maraca |
|---|---|
| Points up, level, down | high, middle, low |
| A shake of the wrist | shake, with a rattle from that controller's speaker |
| Points across, towards the other hand | the other side, for the notes that want both maracas there |
| L3 held for a second | makes how you hold it now the middle, and straight ahead |
| Touchpad press, Options (either hand) | insert coin, start |

Each controller needs its own signed-in PS5 user (guests will do), and *Use Second Controller for Assistance* must be
off. The first controller is player 1's left hand and the second the right, then player 2's: Settings > Controls >
Player order changes that. Settings > Controls > Maracas has the high, low and side
angles, Reach the other side (off, a hand always plays its own), the shake sensitivity, a reverse, the sound, and Show maraca heights, which puts each controller's angle on the screen
while you set them. With one controller, or with it off, the sticks place the maracas (left and right) and Cross
shakes the left one, Circle the right. It hasn't been tried on a console yet.

It plays Samba de Amigo and Ver. 2000, with its Hustle mode. Any height will do at Height Select (in Ver. 2000 the
maracas reach 190, 150 and 110 cm). Player 2 joins with Options. If a hand held level doesn't light its circle, raise it
once: the games wait for each hand to move.

**Players.** Each controller is a player, two on most cabinets and up to four on those made for four (Guilty Gear Isuka,
Power Stone 2, Ring Out 4x4, Dirty Pigskin Football). Each player's touchpad puts in their own coin. Settings >
Controls > Player order says which controller is which player.

**Buttons** in the game menu lists the game's own controls by the names on its cabinet (Light Punch, Gear Up, Trigger).
Left and Right move one to another button of the controller, and the control that was there takes its old button. It
applies to every player, is kept for that game and is used instead of Settings > Controls > Button mapping there;
**Reset to defaults** goes back to it. In a driving game a pedal moved to L2 or R2 stays analog, and the gears
(L1 and R1 at first) can be moved too.

**Enable Test Menu** in the game menu (off for every game at first, kept for each game) turns the D-pad into the
cabinet's test and service buttons: a press of up is test, a press of down is service. Off, nothing presses
them: L3 and R3 never reach a game.

## Settings worth knowing

- **Settings > Graphics > Internal resolution**: 1440 x 1080 is the sharpest that fits the screen, but some 2D games
  can show thin lines between their sprites with it. Native or 2x keeps them clean.
- **Settings > Controls > Help when a game starts**: the buttons at the bottom left as a game starts, for a few seconds
  or not at all.
- **Settings > Library > Hide non-working games and non-games**: on by default. A hidden game's Details says why.
- **Settings > System > Games folders** and **NFS shares**: where else to look for games.

## Known limitations

- **Beta.** Flycast runs without its JIT memory tricks (fastmem) for now, so some heavier games may be slow.
- Games that need linked cabinets, satellite seats, an online network, cards to scan or a cabinet's own hardware can't
  be played, or not as they were meant to be, and are hidden by default: World Club Champion Football,
  Star Horse, Derby Owners Club, Dragon Treasure, Driving Simulator, Mushiking, Dinosaur King, Love and Berry
  and others.
- **Ferrari F355 Challenge** (Deluxe) and **F355 Challenge 2** run on their four linked boards and three screens. **F355
  Challenge Twin** is for one player on one screen, or for two in split screen. They have no save states, and take about a
  minute to start, as in the arcade. **Screens** in the game menu picks how the three are shown. f355.zip needs f355dlx.zip beside it, the others
  f355bios.zip.
- **Split screen** for two players, each with their own controller: F355 Challenge Twin, **Virtual-On Oratorio Tangram**,
  **Spikers Battle** and **OutTrigger** against each other (in Virtual-On one presses Start, then the other joins),
  **SlashOut** together, **Spawn** against each other or as a team. A second
  controller on as the game starts, or Settings > Graphics > Split screen, picks it. No save states in split screen.
- **Virtual-On Oratorio Tangram** is played with both sticks, its two levers: L2 and R2 are their triggers, L1 and R1 their
  turbo buttons.
- **OutTrigger** is played with both sticks: the left one walks, the right one is its trackball, which aims. R2 fires, R1
  changes weapon and L2 jumps, as Cross, Circle and Square do.
- The medal pushers (UNO the Medal, Puyo Puyo! The Medal Edition...) start, but their medals aren't simulated.
- The controller doesn't rumble: Flycast sends none for these boards.

## Logs

The logs are in `/data/NaomiStation/logs/`: `NaomiStation.log` for the last run and `NaomiStation.old.log` for the one
before. To fetch them over etaHEN's FTP server (replace the address with your PS5's):

```bash
for f in NaomiStation.log NaomiStation.old.log; do curl -sS --fail -o "$f" "ftp://192.168.1.10:2121/data/NaomiStation/logs/$f"; done
```

## Building from source

This repository is StubStation-PS5's source with NaomiStation's README, as every Station app is
([`docs/STATION.md`](docs/STATION.md)). On Linux or WSL (Ubuntu 24.04):

```bash
sudo apt install clang-18 lld-18 llvm-18 make ninja-build ccache pkg-config python3 python3-venv tar unzip wget curl cmake
gh auth login                                             # the build downloads the PS5's Vulkan driver with gh
git clone <this repository> NaomiStation && cd NaomiStation
git submodule update --init --recursive third_party/rcheevos
git submodule update --init third_party/swanstation      # its libretro headers
git clone --recursive https://github.com/flyinghead/flycast third_party/flycast
SYSTEM=naomi make                                         # -> dist/PPSA98661/ and NaomiStation-PS5-v<version>.zip
```

`tools/build-flycast.sh` copies Flycast to `build/flycast-src`, applies `tools/flycast-ps5.patch` and builds it into
one archive the app links. `tools/test-flycast.sh <game.zip> <BIOS folder>` runs a game on a PC (Vulkan through Mesa's
lavapipe) to check the core without a console.

## Credits

- **NaomiStation-PS5**: JJBurtenshaw.
- **[Flycast](https://github.com/flyinghead/flycast)**, the emulator: flyinghead and its contributors,
  GPL-2.0-or-later.
- **The shelf**: [StubStation-PS5](https://github.com/JJBurtenshaw/StubStation-PS5)'s interface, after
  [SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by AngelXex.
- **Vulkan**: RADV (Mesa's driver for AMD GPUs), ported to the PS5 by Mihawk-99.
- **The game list**: names, makers and years from [MAME](https://www.mamedev.org).
- **Pictures**: libretro-thumbnails, and scraping using Arcade Database by motoschifo
  (https://adb.arcadeitalia.net).
- Everything else, with its licence: [`systems/naomi/THIRD-PARTY.txt`](systems/naomi/THIRD-PARTY.txt).

**Made with AI.** The Station apps' changes to SwanStationPS5 were written with Anthropic's Claude, directed and tested
on a PS5 by JJBurtenshaw.

## Legal

NaomiStation is free software under the GNU General Public License v3 or later ([`LICENSE`](LICENSE)), as is
SwanStationPS5. No game is included: use ROM sets of your own. It is not affiliated with Sega, Sammy or Sony. Sega,
Naomi and the games' names are trademarks of their owners; PlayStation and PS5 are trademarks of Sony Interactive
Entertainment.
