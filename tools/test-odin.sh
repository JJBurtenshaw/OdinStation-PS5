#!/usr/bin/env bash
# OdinStation - builds the Odin core for this PC (tools/build-odin.sh with the host's clang) and runs
# cores/odin/test/odin_smoke.c on a set: the core's loading, frames, sound and state size, before the PS5.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/test-odin.sh                                  the checks that need no game (refusals)
#                                                       and the internal resolution's, on the PC's Vulkan (odin_scale_test)
#   tools/test-odin.sh <games folder> <set> [frames]    a game: e.g. ~/mame/roms radikalb 1800 (writes build/odin-pc/<set>.ppm)
set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
out="$root/build/odin-pc"
ODIN_COMPILER=${ODIN_COMPILER:-clang++-18} ODIN_C_COMPILER=${ODIN_C_COMPILER:-clang-18} ODIN_OUT="$out" \
    bash "$root/tools/build-odin.sh"
include=${LIBRETRO_INCLUDE:-$root/third_party/swanstation/dep/libretro-common/include}
"${ODIN_C_COMPILER:-clang-18}" -O1 -I"$include" "$root/cores/odin/test/odin_smoke.c" "$out/libodin.a" \
    -lstdc++ -lm -pthread -o "$out/odin_smoke"
assets="$root/third_party/odin"   # odin-games.json
if [[ $# -ge 2 ]]; then
    "$out/odin_smoke" "$assets" "$1" "$2" "${3:-1800}" "$out/$2.ppm"
    exit
fi
empty=$(mktemp -d)
trap 'rm -rf "$empty"' EXIT
check() { # what the core must answer: its log line
    local set=$1 want=$2 log
    log=$("$out/odin_smoke" "$assets" "$empty" "$set" 2>&1 || true)
    grep -q -- "$want" <<<"$log" || { echo "FAIL $set: expected \"$want\", got:"; echo "$log"; exit 1; }
    echo "ok   $set: $want"
}
check nosuchgame "not in Odin's game list"
check airtrix "missing"
check atvtrack "missing"
check smashdrv "missing"
check rollext "missing"
check radikalb "missing"
check speedup "its files aren't all there"
# The internal resolution, 1x to 4x: the core's file in a test of its own, with Odin's objects
odin="$assets"
vulkan_include=${VULKAN_INCLUDE:-$root/.deps/native/radv-release/include}
mapfile -t objects < <(find "$out/obj" -name '*.o' ! -name '*odin_libretro.cpp.o' | sort)
own_test() { # a test that takes the core's file in whole
    "${ODIN_COMPILER:-clang++-18}" -std=c++20 -O1 -march=znver2 -fno-access-control -DHAVE_STDINT_H -DDTOA_ENABLED=0 -DZ7_ST \
        '-DODIN_CORE_VERSION="test"' -DODIN_NO_SDL -DVK_ENABLE_BETA_EXTENSIONS -I"$out/patched/src" -I"$odin/src" \
        -I"$odin/src/miniz" -I"$odin/src/lzma" -I"$out/include" -I"$odin/3rdparty/jansson/src" -I"$include" -I"$vulkan_include" \
        "$root/cores/odin/test/$1.cpp" "${objects[@]}" -pthread -ldl -lm -o "$out/$1"
}
# The racing wheel: which games take it, what they read and feel
own_test odin_wheel_test
"$out/odin_wheel_test" "$assets/odin-games.json"
own_test odin_link_test # built here; it runs with a game: build/odin-pc/odin_link_test (its head says how)
own_test odin_scale_test
status=0
"$out/odin_scale_test" ${ODIN_PICTURES:+"$ODIN_PICTURES"} 2>"$out/odin_scale_test.log" || status=$?
(( status == 0 || status == 77 )) || { tail -20 "$out/odin_scale_test.log"; exit 1; } # 77: no Vulkan here
echo "all checks passed"
