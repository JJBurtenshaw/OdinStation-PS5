#!/usr/bin/env bash
# RedStation - builds Beetle VB (Mednafen's Virtual Boy emulator as a libretro core, GPL-2.0-or-later) for the PS5 as one
# static archive, packed the way tools/build-geargrafx.sh packs Geargrafx.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/build-beetle-vb.sh   -> build/beetle-vb-ps5/libbeetlevb.a
#
# Sources:
#   BEETLE_VB_SOURCE  a checkout of Beetle VB (default third_party/beetle-vb), e.g.
#                     git clone https://github.com/libretro/beetle-vb-libretro third_party/beetle-vb
#                     Built as its Makefile.common lists it, unchanged, with 32-bit pixels and without its OpenGL VR
#                     view (RedStation shows the two eyes itself: src/core/stereo.c).
#
# The archive is self-contained: every object is linked into one relocatable object, every symbol but the libretro API
# is made local, and those are renamed vb_retro_*. Beetle VB has no libchdr (cartridges only).
#
# BEETLE_VB_COMPILER: a host clang instead of the PS5 one, to try the build and the packing on a PC
#                     (tools/test-beetle-vb.sh); the archive then goes to build/beetle-vb-host.

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
vb=${BEETLE_VB_SOURCE:-$root/third_party/beetle-vb}
if [[ -z ${BEETLE_VB_COMPILER:-} ]]; then out="$root/build/beetle-vb-ps5"; else out="$root/build/beetle-vb-host"; fi
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}

[[ -f $vb/Makefile.common && -f $vb/libretro.cpp && -d $vb/mednafen/vb ]] || {
    echo "Beetle VB source missing in $vb: clone it there (git clone https://github.com/libretro/beetle-vb-libretro third_party/beetle-vb) or set BEETLE_VB_SOURCE" >&2
    exit 2
}

# The sources, as Makefile.common lists them without OpenGL (no glsym) and with the Blip_Buffer it needs (NEED_BLIP)
mapfile -t sources < <(sed -n 's/\\$//; s/^[ \t]*//; s/^SOURCES_C[X]* *+= *//; s/[ \t]*$//; /^\$(.*)\/[^ ]*\.c\(pp\)\?$/p' "$vb/Makefile.common" |
    grep -v glsym | sed "s#\$(CORE_EMU_DIR)#$vb/mednafen/vb#; s#\$(MEDNAFEN_DIR)#$vb/mednafen#; s#\$(LIBRETRO_COMM_DIR)#$vb/libretro-common#; s#\$(CORE_DIR)#$vb#" | awk 'NF')
(( ${#sources[@]} >= 10 )) || { echo "couldn't read the source list from $vb/Makefile.common" >&2; exit 1; }
for s in "${sources[@]}"; do
    [[ -f $s ]] || { echo "Beetle VB's Makefile.common lists $s, which isn't there" >&2; exit 1; }
done

if [[ -z ${BEETLE_VB_COMPILER:-} ]]; then
    sdk="${PS5_PAYLOAD_SDK:-$root/.deps/native/ps5-payload-sdk}"
    [[ -d $sdk ]] || bash "$root/tools/setup-native-dependencies.sh" >/dev/null
    export PS5_PAYLOAD_SDK=$sdk USE_CCACHE=0
    cc=(sh "$root/tooling/prospero-clang18")
else
    cc=("$BEETLE_VB_COMPILER")
fi
llvm=$(dirname "$(command -v llvm-ar-18 || command -v llvm-ar)")
ar="$llvm/llvm-ar-18"; [[ -x $ar ]] || ar="$llvm/llvm-ar"
objcopy="$llvm/llvm-objcopy-18"; [[ -x $objcopy ]] || objcopy="$llvm/llvm-objcopy"
nm="$llvm/llvm-nm-18"; [[ -x $nm ]] || nm="$llvm/llvm-nm"
lld=$(command -v ld.lld-18 || command -v ld.lld)

# Beetle VB's libretro Makefile's flags (32-bit pixels, Blip_Buffer), for the PS5's CPU; no HAVE_VR or HAVE_OPENGL
version=$(git -C "$vb" describe --tags --always 2>/dev/null || echo unknown)
common=(-O2 -DNDEBUG -fPIC -ffunction-sections -fdata-sections -fno-strict-aliasing -march=znver2 -mtune=znver2
    -DWANT_32BPP -DFRONTEND_SUPPORTS_RGB565 -DMEDNAFEN_VERSION=\"0.9.31\" -DMEDNAFEN_VERSION_NUMERIC=931
    -DSTDC_HEADERS -D__STDC_LIMIT_MACROS -D__LIBRETRO__ -DINLINE=inline "-DGIT_VERSION=\" $version\""
    -I"$vb" -I"$vb/mednafen" -I"$vb/mednafen/include" -I"$vb/mednafen/hw_sound" -I"$vb/mednafen/hw_cpu"
    -I"$vb/mednafen/hw_misc" -I"$vb/libretro-common/include")

mkdir -p "$out/obj"
stamp="$version $(printf '%s ' "${common[@]}" "${cc[@]}" | sha256sum | cut -c1-16)"
if [[ ! -f $out/obj/.stamp || $(cat "$out/obj/.stamp") != "$stamp" ]]; then
    rm -rf "$out/obj"
    mkdir -p "$out/obj"
    echo "$stamp" >"$out/obj/.stamp"
fi

echo "==> [beetle-vb] building $version (${#sources[@]} files, $jobs jobs)"
compile() {
    local src=$1 obj=$2
    if [[ $src == *.cpp ]]; then
        "${cc[@]}" "${common[@]}" -std=c++11 -fno-exceptions -fno-rtti -w -c "$src" -o "$obj"
    else
        "${cc[@]}" "${common[@]}" -std=gnu99 -w -c "$src" -o "$obj"
    fi
}
objects=()
pids=()
for src in "${sources[@]}"; do
    rel=${src#"$vb/"}
    obj="$out/obj/${rel//\//_}.o"
    objects+=("$obj")
    if [[ ! -f $obj || $src -nt $obj ]]; then
        compile "$src" "$obj" &
        pids+=($!)
        if (( ${#pids[@]} >= jobs )); then
            wait "${pids[0]}" || { echo "compiling Beetle VB failed" >&2; exit 1; }
            pids=("${pids[@]:1}")
        fi
    fi
done
for pid in "${pids[@]}"; do
    wait "$pid" || { echo "compiling Beetle VB failed" >&2; exit 1; }
done

echo "==> [beetle-vb] isolating its symbols"
work="$out/isolate"
rm -rf "$work"
mkdir -p "$work"
"$lld" -r -o "$work/beetlevb.o" "${objects[@]}"
"$nm" --defined-only --extern-only "$work/beetlevb.o" | awk '{print $NF}' | grep -E '^retro_' | sort -u >"$work/api.txt"
grep -q '^retro_run$' "$work/api.txt" || { echo "no retro_* symbols in Beetle VB's libretro core" >&2; exit 1; }
sed 's/.*/& vb_&/' "$work/api.txt" >"$work/rename.txt"
"$objcopy" --keep-global-symbols="$work/api.txt" "$work/beetlevb.o" "$work/beetlevb-local.o"
"$objcopy" --redefine-syms="$work/rename.txt" "$work/beetlevb-local.o" "$work/beetlevb-ps5.o"
rm -f "$out/libbeetlevb.a"
"$ar" rcs "$out/libbeetlevb.a" "$work/beetlevb-ps5.o"
echo "==> [beetle-vb] $(grep -c '^retro_' "$work/api.txt") libretro functions as vb_retro_*"
echo "==> [beetle-vb] $out/libbeetlevb.a"
