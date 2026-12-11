<p align="center"><img src="systems/stub/art/station-logo.png" width="240" alt="StubStation logo"></p>

# StubStation-PS5

> ## ⚠️ THIS IS NOT AN EMULATOR
>
> StubStation plays **no games**: only its own test games, made to test your console, your TV and the interface.
> To play Saturn, PC Engine, Mega Drive / Sega CD / 32X or Super Nintendo games, use YmirStation, TurboStation,
> MegaStation or CycleStation.

**A test app for jailbroken PS5**, by JJBurtenshaw.

StubStation is the interface of YmirStation, TurboStation, MegaStation and CycleStation, with a small built-in test
core where their emulator would be: the interface of [SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by
AngelXex, reworked for any system. Everything around the emulator works as it does in those apps: the shelf, starting
a game, the game menu, save states, saves, settings, NFS shares and scraped art.

It is also the source of every one of them: this repository builds all five apps (*Building from source*, below).

<p align="center">
  <img src="docs/screenshots/test-games.jpg" width="49%" alt="StubStation's test games in the grid, in a green theme">
  <img src="docs/screenshots/setup-phone.jpg" width="49%" alt="The setup's second step: the whole setup from a phone, with its QR code">
  <img src="systems/saturn/docs/screenshots/turn-case.jpg" width="49%" alt="YmirStation: Primal Rage's case turned to show its spine">
  <img src="systems/pce/docs/screenshots/details.jpg" width="49%" alt="TurboStation: Lords of Thunder's details">
  <img src="systems/md/docs/screenshots/shelf.jpg" width="49%" alt="MegaStation: Sonic the Hedgehog 2 on the shelf">
  <img src="systems/snes/docs/screenshots/open-box.jpg" width="49%" alt="CycleStation: Kirby's Dream Land 3's box open, its cartridge out in front">
</p>

## What it's for

- **Checking your setup before an emulator is involved**: whether your TV's VRR follows a game's own frame rate,
  whether 120 Hz works, your controllers (up to four), the sound, an NFS share, or a library of scraped art.
- **Trying the interface**: its themes, the shelf's cases, the game menu, save states and the Saves screen, with games
  that start at once and need no BIOS.
- **Building a new app**: a new system starts as a copy of StubStation, running the test core until its emulator is in
  ([`docs/STATION.md`](docs/STATION.md)).

A notice says it isn't an emulator each time StubStation starts; Settings > About > Startup notice turns it off.

## The test games

They come in the release zip, in its `test-games` folder (and are in
[`systems/stub/test-games/`](systems/stub/test-games/) here): seventeen `.stub` files, and the covers of the case tests.
Copy the whole folder's files (the `.png` files too) to `/data/StubStation/games/`.

| Test game | What it shows | What to look for |
|---|---|---|
| **Frame Pacing** 50, 57.5, 59.94, 60, 60.0988 and 120 Hz | its rate, a bar sweeping at a steady speed, eight boxes lit one a frame | the bar moving without a stutter and every box lit in turn (none skipped, none twice) |
| **Test Pattern** (USA, Europe, Japan) | colour bars, every player's buttons, a square moved by the D-pad | each button lights its box; Cross plays a tone; each lands in its region's tab on the shelf |
| **Button Check** | the same, for the controllers | every button of every pad, with Settings > Controls > Multitap for four players |
| **Case tests**: Jewel, Tall, DVD, Snap, 32X Snap, Cardboard Box (USA, Japan) | one of each kind of case on the shelf, and what comes out of it as the game starts | the case's shape and art; a disc spinning out of a jewel case, a cartridge out of a snap case or a box |

Every test game also tests the rest of the app: Circle adds one to a counter kept in the game's save RAM (the Saves
screen lists it), and the game menu's save states keep the square where it was.

### Frame pacing

Each game's frames are shown when its own clock says, the TV following with VRR. The Frame Pacing games show whether it
does on your TV:

- **With VRR on** (in the PS5's Screen and Video settings, on a TV that has it), every rate is smooth, 57.5 Hz too:
  the TV refreshes when each frame is ready.
- **Without VRR**, a game within 1% of the TV's rate (59.94, 60 and 60.0988 Hz on a 60 Hz TV) is held to it and stays
  smooth; 50 and 57.5 Hz show a regular stutter, as they would on any fixed-rate screen.
- **120 Hz** is smooth only when the picture is sent at 120 Hz: Settings > Display > Video output shows the mode in use
  and whether VRR was detected.

How it works: [`docs/FEATURES.md`](docs/FEATURES.md).

### Case tests

Each case test is one game in one kind of case, as the apps use them: a CD jewel case (TurboStation, the Sega CD), a
tall case (Saturn and Sega CD games with tall covers), a DVD case (Settings > Library > Case style), a Mega Drive snap
case, a 32X one, and a Super Nintendo or Super Famicom cardboard box. Open a game's details to see its case: L3 turns
it round to its back, Triangle opens it.

## What's new

The interface's latest round of improvements, shared by every Station app:

- **Brazilian Portuguese** throughout: the Portuguese translation is Português (Brasil), every line reread (tela,
  console, arquivo, controle, salvar).
- **Battery saves written on a thread of their own**: a game that changes its save often no longer delays a frame each
  time it's written.
- **Video output** says plainly what's known about VRR, without the 60 Hz figures that made a 120 Hz TV look as if it
  weren't working.
- **Covers**: Skraper's box fronts in `media/images` (its Recalbox layout) are found, and *Look for every missing cover*
  looks beside your games first, so it works with downloads off too.
- A zipped folder of scraped pictures beside the games (`media.zip`, `images.zip`...) is no longer listed as a game.
- **After an update**, a notice gives the new version and says your settings were kept; *Reset to Factory Settings* is
  in Settings > System, asked first. The game menu's *Reset* asks first too, so a stray press doesn't lose your
  progress.
- **The shelf's tabs**: the chosen tab says how many games it holds, whichever tab it is.
- **Settings from your phone**: a page at a time, each ending with Continue and the last with Done; the keyboard stays
  open while you type, and a new NFS share starts with your last one's server and folder.

## Also in the app

- **Built for NFS shares**: games play straight from a NAS or PC on your network; a disc is read ahead into the
  console's memory as you play, so a game that jumps across its disc doesn't stutter (Settings > System).
- **Your scraped art**: covers, box backs, spines, screenshots, title screens and disc and cartridge scans already
  scraped with Skraper, Skyscraper, ES-DE or RetroArch, beside your games, are used before anything downloaded
  (Settings > Library > Use scraped art beside games) (see *Covers: scrape your games with Skraper*).
- **Zipped games and BIOS packs**: in the apps, a zipped game plays as it is, and a zip in the BIOS folder counts as
  the files in it.
- **Settings from your phone**: every setting is also on a page in your phone's or computer's browser, on the same
  network (turn it on in Settings > System > Settings from your phone, and scan its QR code); the first start's setup
  can be done from there too, a page at a time (each ends with Continue, the last with Done). A new NFS share
  starts with your last one's server and folder, as on the console.
- **Eight themes**: StubStation's own four (Station, Station Grey, Dusk and Granite) and Arcade, Bubblegum, Midnight
  and Terminal, each with its own colours, fonts and shelf.

More detail: [`docs/FEATURES.md`](docs/FEATURES.md).

## What you need

- **A jailbroken PS5** with [etaHEN](https://github.com/etaHEN/etaHEN) and kstuff loaded.
- **[ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus)**, loaded at every boot: it puts StubStation on the
  home screen from `/data/homebrew/PPSA98644/`.
- **An FTP client**, such as etaHEN's FTP server on port 2121 with FileZilla.

> **No BIOS and no games are needed**: the test core needs neither, and its test games come with it.

## Getting started

1. **Download** `StubStation-PS5-v<version>.zip` (for example `StubStation-PS5-v1.1.0.zip`) from the
   [latest release](../../releases/latest) and extract it: it holds the `PPSA98644` folder and the `test-games` folder.
2. **Install the app**: copy the `PPSA98644` folder to `/data/homebrew/` over FTP, then set its permissions to `777`
   (in FileZilla: right-click the folder → *File permissions* → `777`, recurse into subdirectories). Without this, the PS5
   says *"Can't start the game or app"* (CE-107750-0).
3. **Restart ShadowMountPlus** (or the console). StubStation appears on the home screen.
4. **Start StubStation once.** It creates its folders in `/data/StubStation/` and opens a short setup: the language, then
   either the whole setup from your phone's or computer's browser (scan the QR code it shows, then *Finished setting
   up*) or the setup's pages one at a time on the console. Pressing Cross through every page keeps the usual choices.
5. **Copy the test games** (the files in the zip's `test-games` folder) to `/data/StubStation/games/`.
6. **Restart StubStation** (or Settings > Library > Rescan library). The shelf opens with the test games.

### Folders

```text
/data/homebrew/PPSA98644/     the app
/data/StubStation/
├── games/                    the test games: .stub files, and covers
├── saves/                    each game's save RAM: <game file's name>.sav
├── saves-export/             saves exported from the Saves screen (.sav)
├── import/                   .sav saves to import
├── states/                   save states
├── covers/                   your own cover images
├── logs/                     the session log (send it with bug reports)
└── StubStation.ini           settings
```

Also read: on USB drives and extended storage (`/mnt/usb0` to `/mnt/usb7`, `/mnt/ext0`, `/mnt/ext1`) a `stub/` or
`StubStation/` folder (Settings > System > Games folder on drives), and the NFS shares of Settings > System > NFS shares.

## Covers: scrape your games with Skraper

Your games look their best with real box art, so if you can, scrape them with [Skraper](https://www.skraper.net/) (art
from [ScreenScraper](https://www.screenscraper.fr/)) and keep its `media` folder beside your games: in the games'
folder, or the one above it. StubStation uses it before anything it downloads, with downloads off too, from the console,
a drive or an NFS share (Settings > Library > Use scraped art beside games, on by default). Select these media in
Skraper (shown here for OutRun). Skraper's folder names don't always say what they hold, so the table below gives the
folder each one is saved in and where StubStation uses it.

<p align="center">
  <img src="docs/screenshots/skraper-media.png" width="100%" alt="Skraper's media for OutRun: Box 2D, Box 2D (back), Box 2D (side), Support, Screenshot, Title screenshot and Wheel">
</p>

Set Skraper's image size to fit 1920×1080, keeping the ratio. Big box scans then come down to 1080 pixels high, the
most StubStation uses, and smaller pictures stay as they are on ScreenScraper (they are never enlarged).

<p align="center">
  <img src="docs/screenshots/skraper-resize.png" width="63%" alt="Skraper's image size: Resize width to 1920, Resize height to 1080, Keep image ratio">
</p>

| In Skraper | Folder in `media` | What's in it | Where it shows |
|---|---|---|---|
| Box 2D | `box2dfront` (or `covers`), or `images` in Skraper's Recalbox layout (beside a `mix` folder, or named with a checksum) | box fronts | the front of each case on the shelf |
| Box 2D (back), Box 2D (side) | `boxes` (or `box2dback`, `box2dside`, `box2dtop`) | box backs and sides | L3 turns a case round to its back; the side goes down its spine (Settings > Library > Box backs, Spines) |
| Support | `support` | **cartridge and disc scans** | the cartridge or disc that comes out of the case when a game starts |
| Screenshot | `screenshot` | gameplay screenshots | a game's details |
| Title screenshot | `screenshottitle` (or `sstitle`) | title screens | a game's details |
| Wheel | `wheels` (or `wheel`) | logos | beside the selected game's name (Settings > Library > Game logos) |

ES-DE's folders (`covers`, `backcovers`, `physicalmedia`, `screenshots`, `titlescreens`, `marquees`) and RetroArch's
(`Named_Boxarts`, `Named_Snaps`, `Named_Titles`) work too. Anything missing is downloaded from libretro-thumbnails when
Settings > Library > Download missing covers is on.

## Controls

| DualSense | Test core |
|---|---|
| D-pad (and the left stick, if Left stick as D-pad is on) | moves the square |
| Cross | a tone, higher with the square higher |
| Circle | adds one to the save counter (in the save RAM) |
| every button | lights its box, for each player |

**During a game**, hold the touchpad and press: R2 fast forward, Square screenshot, Triangle start/pause the timer, Circle
reset it. The game menu (save states, settings) opens with the buttons chosen in Settings > Controls > Game menu:
touchpad + R3, L3 + R3 or Options + touchpad.

## Settings worth knowing

- **Settings > Display > Video output**: the rate the picture is sent at (Automatic, 60 Hz or 120 Hz), the mode in use
  and whether VRR was detected. **Show FPS** puts the frame rate in the corner.
- **Settings > Controls**: the Multitap (up to four players), the left stick as a D-pad.
- **Settings > Library**: the case style (jewel cases, DVD cases, or by cover), the disc and cartridge animations.
- **Settings > About > Startup notice**: the "This is not an emulator" notice at each start.
- **Per game**: press the left and right triggers at the top of Settings to change a setting for one game only.
- **Settings > System > Reset to Factory Settings**: every setting back to how it was when StubStation was installed,
  and every game's own settings removed (your games, saves and save states stay). It asks first. After an update
  your settings are kept; this is the way back if something goes wrong.

## Known limitations

- It plays no games: only its test games (`.stub` files). Use YmirStation, TurboStation, MegaStation or CycleStation
  for games.
- The test core makes simple tones, not music: enough to hear that sound plays, and its delay.

## Building from source

On Linux or WSL (Ubuntu 24.04):

```bash
sudo apt install clang-18 lld-18 llvm-18 make ninja-build ccache pkg-config python3 python3-venv tar unzip wget curl cmake gh
gh auth login                                            # the build downloads the PS5's Vulkan driver with gh
git clone <this repository> StubStation && cd StubStation
tools/station/build.sh stub                              # -> dist/PPSA98644/ and StubStation-PS5-v<version>.zip
```

No emulator is downloaded: the test core is part of the app. `tools/make-stub-test-games.py` makes the test games.

### Every app

This repository is the source of all five apps. StubStation is its own app: its `assets/` (case art) and this README
are the top-level ones, and `make` alone builds it. Each app's `sce_sys/` (title ID, icon, backgrounds) is in
`systems/<system>/sce_sys/`; the top-level `sce_sys/` is a copy of the repository's own app's, for homebrew stores that
read a repository for its app (StubStation's here, and each app's in its own repository). Each other app has a folder of
its own:

| App | Folder | Emulator (cloned by the build, at the version each release was tested on) |
|---|---|---|
| YmirStation | `systems/saturn/` | [Ymir](https://github.com/ymir-emu/Ymir) |
| TurboStation | `systems/pce/` | [Geargrafx](https://github.com/drhelius/Geargrafx) |
| MegaStation | `systems/md/` | [BlastEm](https://www.retrodev.com/blastem/) |
| CycleStation | `systems/snes/` | [bsnes](https://github.com/bsnes-emu/bsnes) |

`tools/station/` builds, sends and publishes them:

```bash
tools/station/build.sh                 # all five (or the ones named: tools/station/build.sh saturn pce)
tools/station/upload.sh                # to the PS5 over FTP, only what changed (PS5_HOST=<address>)
tools/station/release.sh               # each app's GitHub repository and release
```

Each app's own repository is this one with its README in place. `tools/station/backup-deps.sh` keeps a copy of
everything the build downloads, which it falls back on if a source is ever gone. A new system starts with
`tools/new-station.py`: [`docs/STATION.md`](docs/STATION.md) takes it from there.
Every command for setting up, building, uploading, publishing, checking and backing up is in
[`docs/COMMANDS.md`](docs/COMMANDS.md).

## Credits

- **StubStation-PS5**: JJBurtenshaw.
- **[SwanStationPS5](https://github.com/darkxex/SwanStationPS5)**, the interface: AngelXex.
- Everything else, with its licence: [`systems/stub/THIRD-PARTY.txt`](systems/stub/THIRD-PARTY.txt).

**Made with AI.** StubStation's changes to SwanStationPS5 were written with Anthropic's Claude, directed and tested on
a PS5 by JJBurtenshaw.

## Legal

StubStation is free software under the GNU General Public License v3 or later ([`LICENSE`](LICENSE)), as is
SwanStationPS5. It is not affiliated with Sony. PlayStation and PS5 are trademarks of Sony Interactive Entertainment.
