# Making a Station app

StubStation (the test app), YmirStation (Saturn), TurboStation (PC Engine), MegaStation (Mega Drive) and CycleStation
(Super Nintendo) are one program: SwanStationPS5's interface with one emulator per app, chosen when building.
StubStation is the repository's own app (its README and case art are the top-level ones, its `sce_sys/` is copied to
the top level for homebrew stores, and `make` alone builds it); every other app has its folder in `systems/`. This guide takes a new system from nothing to a working app.
MegaStation (`md`) is the example throughout.

## 1. How the apps are put together

| Where | What |
|---|---|
| `src/profiles/<system>.h` | the app's name, title ID, data folder, version, and the switches saying what kind of system it is |
| `src/SwanStationPS5.h` | picks the profile from `STATION_SYSTEM_<SYSTEM>` (set by the Makefile); `Settings`, the settings' fields |
| `Makefile` | `SYSTEM=<system>`: the profile, the `sce_sys` art, and `APP_CORE`, the emulator built and linked |
| `src/core/host.c` | runs the emulator's libretro core: its functions (`CoreApi`), options, controllers, BIOS, saves, states |
| `src/ui/settings_<system>.inc` | the system's settings rows |
| `src/config.c` | reads and writes the settings (`<App>.ini`) |
| `systems/<system>/` | `sce_sys/` (param.json, icon, backgrounds), `assets/` (copied over `assets/`), `art/`, README, licences (StubStation's `assets/` and README are the top-level ones; the top-level `sce_sys/` is a copy of the repository's own app's, which `tools/station/release-one.sh` puts in each app's repository) |
| `src/core/stub_core.c` | the test core: the emulator until the real one is in |

Code for one system only sits under its own `#if defined(STATION_<SYSTEM>)` (`STATION_PCE`, `SwanStationPS5_CORE_YMIR`
for the Saturn). Code every Station app shares is under `SwanStationPS5_STATION`. Code that depends on the kind of
system tests a switch from the profile, never a system's name.

## 2. Start it

```bash
python3 tools/new-station.py gb PocketStation PPSA98648 --accent '#8bc34a'
make SYSTEM=gb
```

That gives an app that installs (`dist/PPSA98648/`), shows its own name, icon, background and case art, keeps its files
in `/data/PocketStation/`, and runs the test core. Pick a title ID nobody uses: YmirStation is PPSA98642, TurboStation
PPSA98643, StubStation PPSA98644, MegaStation PPSA98645, CycleStation PPSA98646, RedStation PPSA98647.

`tools/station/` builds and uploads any system: `tools/station/build.sh gb && tools/station/upload.sh gb`.

## 3. The profile's switches

| Switch | Meaning | Saturn | PC Engine | Stub |
|---|---|---|---|---|
| `STATION_ROM_EXTENSIONS "pce;sgx"` | files that are a game by themselves (cartridges); disc images (`.chd`, `.cue`, `.iso`, `.m3u`) always are | | ✓ | `stub` |
| `STATION_NAME_REGIONS` | no serials: a game's region comes from its file name (`(USA)`, `(JP)`), no "No serial" tag | | ✓ | ✓ |
| `STATION_SAV_SAVES` | the Saves screen lists `saves/<game>.sav`, the core's save RAM (`src/ui/sav_saves.inc`) | | ✓ | ✓ |
| `STATION_JEWEL_ONLY` | every game in a CD jewel case, its cover stretched to fill it. Without it: tall cases too, as YmirStation's (Settings > Library > Case size: by the cover's shape, all square, all tall); the tall case's art is then built and kept | | ✓ | |
| `STATION_DVD_ONLY` | every game in a DVD case (an Amaray keep case: PS2, GameCube, Wii...), the CD on the hub inside | | | |
| `STATION_CASE_CHOICE` | Settings > Library > Case style: jewel cases, DVD cases, or by cover (a DVD-shaped cover, 1.3 to 1.55 times as high as wide, gets a DVD case), to try them | | | ✓ |
| `STATION_NO_CHD` | the core exports no libchdr: no `.chd` hashes for achievements | | | ✓ |
| `STATION_NO_BIOS` | nothing to say about a BIOS (Settings > About) | | | ✓ |
| `STATION_TEST_CORE` | the test core is the emulator | | | ✓ |
| `STATION_SETTINGS_INC` | the settings rows' file | | | ✓ |
| `STATION_CREDITS_AUTHOR`, `_EMULATOR` | Settings > About's credits | | | ✓ |
| `STATION_ART_PREFIX`, `STATION_THUMBNAILS`, `STATION_BEZELS`, `STATION_BEZEL_FOLDER` | where covers, title screens, gameplay pictures and bezels come from | | | ✓ (none) |
| `STATION_SHELF_TIP`, `_DRIVES_TIP`, `_BIOS_TIP` | the empty shelf's lines | | | ✓ |

The Saturn and the PC Engine keep their own code for some of these (they came first); a new system uses the switches.

## 4. Games, art and settings

**Games.** Set `STATION_ROM_EXTENSIONS` to the system's cartridge files (`"md;gen;bin"` would make every `.bin` a game:
leave out an extension disc images use). A system with several media whose art lives in different folders (the PC
Engine's HuCards, CDs and SuperGrafx cards) says which a game is in `library_media()` (`src/library.c`), with
`LIBRARY_MEDIA_COUNT` in `src/library.h`.

**Art.** Name libretro-thumbnails' folder in `STATION_THUMBNAILS` (`"Sega_-_Mega_Drive_-_Genesis"`) and The Bezel
Project's in `STATION_BEZELS` / `STATION_BEZEL_FOLDER`, then write the lists the app matches games against:

```bash
python3 tools/make-art-index.py --system md Sega_-_Mega_Drive_-_Genesis MegaDrive MegaDrive
```

Covers are found by the game's file name, as No-Intro and Redump name their files.

**Settings.** `settings_<system>.inc` takes SwanStationPS5's PlayStation rows out (`DROP`), puts the system's in their
place (`SWAP`) and adds rows to a tab (`ADD`). A new setting needs: a field in `Settings` (`src/SwanStationPS5.h`), its
default, reading and writing in `src/config.c` (under `#if defined(STATION_MD)`), a row, and what it does in
`src/core/host.c` (a core option in an `apply_md_options`, like `apply_pce_options`). `settings_pce.inc` is the full
example: emulation choices, a six-button pad, turbo buttons with a slider, a multitap.

**Split screen.** For a system whose core code can run linked machines, `STATION_SPLIT_SCREEN` in the profile (the most
players, 2 to 4) puts the shared row at the end of Settings > Controls: Off, Auto, 2 players, 3 players, 4 players. Without
it the app has no such row. The setting is one for the whole app, saved as `split_screen` (0 Auto, 1 Off, 2 to 4 players;
Supermodel's `LinkedPlayers` has the same values). As a game starts, the shared code counts the controllers that are switched on for
Auto, and makes them the first players; `host_load`'s code for the core asks `host_split_players(<the most this game links>)` once and runs that many machines,
1 being the usual single one. `STATION_SPLIT_GROUP` changes the row's heading ("Linked cabinets") and `STATION_SPLIT_HELP` its
help, to name the games (add its translations to `src/i18n.c`). The test core shows it in StubStation.

**Cases.** Pick the cases the system's games came in: CD jewel cases only (`STATION_JEWEL_ONLY`), jewel and tall cases
(neither switch: a tall cover gets a tall case, as North American Saturn and Mega Drive games), or DVD cases
(`STATION_DVD_ONLY`; the case is built in `src/ui/case3d.c`, its spine `case_dvd_spine.png` with the app's name). Take
`STATION_CASE_CHOICE` out once the choice is made, then run the case art script again (below).

**Looks.** `tools/make-station-art.py md` drew the placeholders from `systems/md/station.txt`. For real art, put the logo
in `systems/md/art/station-logo.png` and run `tools/make-ymirstation-case-textures.py --system md` again;
`tools/make-turbostation-art.py` shows how TurboStation made its icon and backgrounds from its pictures. Themes and
their fonts are in `src/ui/theme.c` (TurboStation has its own four; others share the Saturn's).

## 5. Plugging in an emulator

The emulator is a libretro core, compiled into the app (the PS5 can't load one at run time).

1. **Licence.** The apps are GPL-3.0: the core must be GPL-compatible (GPL, LGPL, MIT, BSD, zlib...). No
   "non-commercial" cores.
2. **Build it into one archive.** Copy `tools/build-geargrafx.sh` to `tools/build-<core>.sh`: it reads the core's
   source list from its libretro Makefile, compiles it with the PS5's clang (`-march=znver2`, no exceptions for
   Geargrafx), links every object into one (`ld.lld -r`), keeps only the `retro_*` functions global and renames them
   with a prefix (`md_retro_*`), so the core's own copies of zlib, libchdr and the rest stay out of the app's way.
   If the core has libchdr and you want `.chd` hashes, export `chd_open`, `chd_close`, `chd_read`, `chd_get_header`
   and `chd_get_metadata` too, renamed the same way (`md_chd_*`), and copy its libchdr headers next to the archive.
   A core whose own Makefile builds it as a static archive can be built by that Makefile and packed the same way:
   `tools/build-blastem.sh` (MegaStation) does that, with a header put in front of every file for what glibc's
   headers give and the PS5's (FreeBSD's) don't.
3. **The Makefile.** In the system's block, `APP_CORE ?= <core>`; then a block for that core, like `geargrafx`'s:
   the archive (`SwanStationPS5_<CORE> := build/<core>-ps5/lib<core>.a`, added to `APP_STATIC_ARCHIVES`), the libchdr
   headers (`SwanStationPS5_CHDR_INCLUDE`), `APP_ASSETS_EXCLUDE`, `APP_ASSETS_OVERLAY`, `APP_THIRD_PARTY`,
   `APP_CORE_LICENSES` (the core's licence, copied into the app), and in the `core:` target, `bash tools/build-<core>.sh`.
4. **`src/core/host.c`.** Declare the renamed functions and `CORE_API("Name", md_)`, under
   `#elif defined(STATION_MD)`, before the test core's block, as Geargrafx's are. Take `STATION_TEST_CORE` (and
   `STATION_NO_CHD`, if the core exports libchdr) out of the profile, and name the `md_chd_*` in
   `src/ra/chd_reader.c`.
5. **What the host does for it**, each under `#if defined(STATION_MD)` in `host.c`, Geargrafx's as the model:
   - **options**: `set_option("<core>_<key>", value)` from the settings, in `apply_md_options`;
   - **controllers**: `core->set_controller_port_device()` for each port, in `apply_devices`;
   - **BIOS**: what `RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY` returns (the BIOS folder, or a folder prepared for the game,
     as TurboStation does for System Cards), and `app_describe_bios` in `src/main.c`;
   - **save RAM**: nothing to do: the host writes `RETRO_MEMORY_SAVE_RAM` to `saves/<game>.sav`, whatever its size;
   - **save states**: the host gives the core room to spare; a core that reads its header from the end of the state
     (Geargrafx) needs its exact size (`host_state_size`);
   - **video**: the core's pixel format (XRGB8888, RGB565 or 0RGB1555) is drawn as it comes.
6. **Test it on a PC first.** `tools/test-geargrafx.sh` builds the core for the PC and runs a game for a few hundred
   frames with `cores/geargrafx/test/`: copy both. A core that works there and not on the PS5 is usually a missing
   libc function (the log says which) or a thread stack too small.

## 6. Releasing

`systems/<system>/README.md` becomes the repository's README. `tools/station/release.sh` makes the repository
(private), pushes the source with that README, and publishes a release with the zip (StubStation-PS5 is the source
itself, with the top-level README):

```bash
tools/station/release.sh md
```

Bump the version in the profile for each release; `contentVersion` in `param.json` follows it (`tools/make_release.py`).
