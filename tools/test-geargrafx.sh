#!/usr/bin/env bash
# TurboStation - the PC test of the Geargrafx core: builds the archive with the host's clang (as the PS5 build packs
# it, symbols renamed gg_retro_*), then loads a HuCard through it and runs it.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/test-geargrafx.sh [game.pce]   (default: a generated 32 KB HuCard that loops forever)
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
gg=${GEARGRAFX_SOURCE:-$root/third_party/geargrafx}
out="$root/build/geargrafx-test"
mkdir -p "$out"
GEARGRAFX_COMPILER=${CC:-clang-18} bash "$root/tools/build-geargrafx.sh"
game=${1:-}
if [[ -z $game ]]; then
    game="$out/loop.pce"
    # JMP $E000 at the start of bank 0, which the reset vector ($FFFE) points at
    python3 - "$game" <<'PY'
import sys
rom = bytearray([0xEA] * 8192)
rom[0:3] = bytes([0x4C, 0x00, 0xE0])
rom[0x1FFE:0x2000] = bytes([0x00, 0xE0])
open(sys.argv[1], "wb").write(rom * 4)
PY
fi
"${CC:-clang-18}" -O1 -I"$gg/platforms/libretro" "$root/cores/geargrafx/test/geargrafx_core_test.c" \
    "$root/build/geargrafx-ps5/libgeargrafx.a" -lstdc++ -lm -lpthread -o "$out/geargrafx-core-test"
cd "$out" && ./geargrafx-core-test "$game"
