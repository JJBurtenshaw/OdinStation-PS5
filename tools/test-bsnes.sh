#!/usr/bin/env bash
# CycleStation - the PC test of the bsnes core: builds the archive with the host's clang (as the PS5 build packs it,
# symbols renamed sn_retro_*), then runs a game through it, cycle-accurate (every speed shortcut off) and then fast,
# and reports how fast each ran on this PC.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/test-bsnes.sh                       a generated cartridge that paints the screen red, checked
#   tools/test-bsnes.sh game.sfc [frames]     a game of yours
#   SNES_BIOS=~/bios tools/test-bsnes.sh game.sfc   with the coprocessors' firmware (dsp1.program.rom...) there
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
bs=${BSNES_SOURCE:-$root/third_party/bsnes}
out="$root/build/bsnes-test"
mkdir -p "$out"
BSNES_COMPILER=${CXX:-clang++-18} bash "$root/tools/build-bsnes.sh"
game=${1:-}
[[ -z $game ]] || game=$(realpath -- "$game") # the test runs in build/bsnes-test
expect=""
if [[ -z $game ]]; then
    game="$out/red.sfc"
    expect=ff0000
    # A LoROM cartridge: at $8000, native mode, colour 0 red in CGRAM, the screen on at full brightness, and a loop
    python3 - "$game" <<'PY'
import sys
rom = bytearray(0x8000)
code = bytes([0x78, 0x18, 0xFB,          # sei; clc; xce
              0xA9, 0x80, 0x8D, 0x00, 0x21,  # lda #$80; sta $2100 (forced blank: CGRAM can be written)
              # as a game does at boot: no layers on the main or sub screen, no colour maths, no interlace (on an
              # accurate console they start as they please)
              0xA9, 0x00, 0x8D, 0x2C, 0x21, 0x8D, 0x2D, 0x21, 0x8D, 0x30, 0x21, 0x8D, 0x31, 0x21,
              0x8D, 0x33, 0x21, 0x8D, 0x05, 0x21,
              0xA9, 0x00, 0x8D, 0x21, 0x21,  # lda #0; sta $2121 (CGRAM address 0)
              0xA9, 0x1F, 0x8D, 0x22, 0x21,  # lda #$1f; sta $2122 (red, low byte)
              0xA9, 0x00, 0x8D, 0x22, 0x21,  # lda #0; sta $2122 (high byte)
              0xA9, 0x0F, 0x8D, 0x00, 0x21,  # lda #$0f; sta $2100 (screen on, full brightness)
              0x80, 0xFE])                   # bra *
rom[0:len(code)] = code
rom[0x7FC0:0x7FD5] = b"CYCLESTATION TEST    "
rom[0x7FD5] = 0x20  # LoROM
rom[0x7FD6] = 0x00  # ROM only
rom[0x7FD7] = 0x08  # 256 KB (as the header counts it)
rom[0x7FD8] = 0x00  # no SRAM
rom[0x7FD9] = 0x01  # North America
rom[0x7FDA] = 0x33
rom[0x7FFC:0x7FFE] = bytes([0x00, 0x80])  # reset vector: $8000
s = sum(rom) & 0xFFFF
rom[0x7FDC:0x7FE0] = bytes([(s ^ 0xFFFF) & 0xFF, (s ^ 0xFFFF) >> 8, s & 0xFF, s >> 8])
open(sys.argv[1], "wb").write(rom)
PY
fi
"${CXX:-clang++-18}" -O1 -x c -I"$bs/bsnes/target-libretro" "$root/cores/bsnes/test/bsnes_core_test.c" -x none \
    "$root/build/bsnes-host/libbsnes.a" -lm -lpthread -o "$out/bsnes-core-test"
cd "$out"
status=0
./bsnes-core-test "$game" "${2:-600}" 1 "$expect" "${SNES_BIOS:-}" || status=1
./bsnes-core-test "$game" "${2:-600}" 0 "$expect" "${SNES_BIOS:-}" || status=1
exit $status
