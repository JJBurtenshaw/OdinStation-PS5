#!/usr/bin/env bash
# RedStation - the PC test of the Beetle VB core: builds the archive with the host's clang (as the PS5 build packs it,
# symbols renamed vb_retro_*), then runs a cartridge through it with RedStation's options and checks both eyes come out;
# the last frame is also written as each of the TV's views (src/core/stereo.c), build/beetle-vb-test/view-*.ppm.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/test-beetle-vb.sh game.vb [frames]
#   VB_SNAP_EVERY=100 VB_PRESS=300:3 tools/test-beetle-vb.sh game.vb 1000   pictures every 100 frames (build/beetle-vb-test),
#                                                                           Start held at frame 300
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
vb=${BEETLE_VB_SOURCE:-$root/third_party/beetle-vb}
out="$root/build/beetle-vb-test"
[[ -n ${1:-} ]] || { echo "usage: tools/test-beetle-vb.sh game.vb [frames]" >&2; exit 2; }
game=$(realpath -- "$1")
mkdir -p "$out"
BEETLE_VB_SOURCE=$vb BEETLE_VB_COMPILER=${CC:-clang-18} bash "$root/tools/build-beetle-vb.sh"
"${CC:-clang-18}" -O1 -I"$vb/libretro-common/include" -I"$root/src" "$root/cores/beetle-vb/test/beetle_vb_core_test.c" \
    "$root/src/core/stereo.c" "$root/build/beetle-vb-host/libbeetlevb.a" -lstdc++ -lm -lpthread -o "$out/beetle-vb-core-test"
cd "$out" && ./beetle-vb-core-test "$game" "${2:-600}" "$out"
