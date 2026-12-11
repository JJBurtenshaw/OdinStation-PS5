<!-- OdinStation's README: the README.md of the OdinStation repository (release-station.sh copies it there; its paths
     are from the repository's root). -->
<p align="center"><img src="systems/odin/art/station-logo.png" width="240" alt="OdinStation logo"></p>

# OdinStation-PS5

> **Work in progress: not playable yet.** The app builds and packages for the PS5, but no game has been run on a
> console. Don't expect anything from it beyond the shelf.

**Odin's arcade emulation for jailbroken PS5**, by JJBurtenshaw. It runs
[Odin](https://github.com/Tovarichtch/Odin) by Réda Chérif-Touil (the SEGA Hikaru and Gaelco 3D arcade emulator)
inside the Station interface that YmirStation, TurboStation, MegaStation and CycleStation share.

## Where it stands

| Board | Games | State |
|---|---|---|
| **Gaelco 3D** | Radikal Bikers, Speed Up, Surf Planet, Football Power | The core is written and builds for the PS5. It hasn't been tried with a game yet. |
| Gaelco C82 | Rolling Extreme | Not started. Its 3D chip is drawn on the CPU, so it should go the same way as the Gaelco 3D board. |
| Gaelco PowerVR | ATV Track, Smashing Drive, Gaelco Football | Not started. Its 3D is drawn on the GPU. |
| SEGA Hikaru | Air Trix, Brave Firefighters, NASCAR, Planet Harriers, Star Wars Racer, Virtual-On Force | Not started. Its 3D is drawn on the GPU, and two SH-4s at 200 MHz need Odin's x86-64 code generation. |

The Gaelco 3D board draws its own picture on the CPU (576 × 432, as Odin does at 1x), so it needs nothing beyond
what every Station app already has. The other boards need Odin's Vulkan renderer moved onto the Station's
presenter, which is the larger job (see *Next steps*).

## Games

Odin opens MAME sets: copy `<set>.zip` (for example `radikalb.zip`) to `/data/OdinStation/games/`. The Gaelco 3D
games also need the boot program of their TMS320C31, `c31boot.bin`. Odin takes it from the game's own set when the
set has it, and otherwise from a shared set (`tms320c31.zip`) in the games folder or the BIOS folder. Odin's game
list (`odin-games.json`) comes with the app, so the sets are checked against the files and CRCs Odin expects.

### Controls (Gaelco 3D)

| Pad | Cabinet |
|---|---|
| Select | Coin |
| Start | Start |
| Left stick | Handlebar, wheel or stick |
| R2 / L2 | Accelerator / brake (analog when the game has a pedal) |
| Cross, Circle, Square, Triangle, L1, R1 | Buttons 1 to 6 as Odin's game list names them (where the list gives a button its own pad input, that one instead) |
| L3 | TEST (operator menu) |
| R3 | SERVICE |

Football Power's ball kicks, the cabinet link, force feedback and the operator settings Odin keeps between runs aren't
in yet.

## Building

This repository is StubStation-PS5's source with one more system, `odin`, as every Station app is
([`docs/STATION.md`](docs/STATION.md)).

```bash
git submodule update --init --depth 1 third_party/odin third_party/rcheevos third_party/swanstation
git -C third_party/odin submodule update --init --depth 1 3rdparty/jansson
gh auth login                    # the build downloads the PS5's Vulkan driver with gh
make SYSTEM=odin                 # dist/PPSA98649/ and dist/OdinStation-PS5-v<version>.zip
```

- `tools/build-odin.sh` builds Odin's machine code and the core (`cores/odin/odin_libretro.cpp`) with the PS5's
  clang for Zen 2, packs them into `build/odin-ps5/libodin.a` with only `odin_retro_*` exported, and copies Odin's
  game list into the app's assets.
- `tools/test-odin.sh` builds the same core for the PC and checks it, without a game (what it refuses) or with one:
  `tools/test-odin.sh ~/roms radikalb 1800` runs 30 s and writes the last frame to `build/odin-pc/radikalb.ppm`.
- `make SYSTEM=odin APP_CORE=stub` builds the app with StubStation's test core instead.

Title ID: PPSA98649. Data folder: `/data/OdinStation`.

## Next steps

1. **Run a Gaelco 3D game** on a PC (`tools/test-odin.sh`) and then on the PS5. Check its speed (the TMS320C31 and
   the 68020 are interpreted), its picture, sound and save states.
2. **The rest of the Gaelco 3D cabinet**: Football Power's ball kicks (Odin's `BallKick`), the operator settings
   Odin keeps in `kept.bin`, and force feedback for Speed Up.
3. **Rolling Extreme** (Gaelco C82): its D3PLUS-4 is drawn on the CPU too, but its TMS320C82 runs through Odin's
   x86-64 code generation, which has to be tried under the PS5's executable memory.
4. **The GPU boards** (PowerVR, then Hikaru): Odin's Vulkan renderer on the Station's `VK_KHR_display` presenter, as
   Supermodel-PS5 did for Model 3. Hikaru also has to keep up with two SH-4s at 200 MHz on Zen 2.

## Credits and licences

- [Odin](https://github.com/Tovarichtch/Odin) by Réda Chérif-Touil, GPL-3.0-or-later (`third_party/odin`).
- The Station interface: [SwanStationPS5](https://github.com/darkxex/SwanStationPS5) by AngelXex, reworked by
  JJBurtenshaw; see [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) and `systems/odin/THIRD-PARTY.txt`.

OdinStation is GPL-3.0-or-later. It plays no games by itself: use your own dumps of arcade boards you own.
