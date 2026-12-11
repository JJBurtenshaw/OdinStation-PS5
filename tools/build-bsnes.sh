#!/usr/bin/env bash
# CycleStation - builds bsnes (the Super Nintendo emulator by Near and its contributors, GPL-3.0) and its own libretro
# core for the PS5 as one static archive, packed the way tools/build-geargrafx.sh packs Geargrafx.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/build-bsnes.sh   -> build/bsnes-ps5/libbsnes.a
#
# Sources:
#   BSNES_SOURCE  a checkout of bsnes (default third_party/bsnes), e.g.
#                 git clone https://github.com/bsnes-emu/bsnes third_party/bsnes
#                 Its libretro core (bsnes/target-libretro) is built by its own makefile: the objects it lists (make's
#                 dry run), compiled with the PS5's clang, without OpenMP and without -march=native. Changed in the build's
#                 copy only: cores/bsnes/patches.
#
# The cycle-accurate parts are all built (the accurate PPU, the DSP, the coprocessors' low-level emulation); which run
# is a core option (src/core/host.c, apply_snes_options). libco switches bsnes's threads with code in the text section
# (cores/bsnes/patches/0002): nothing is made executable at run time.
#
# The archive is self-contained: every object is linked into one relocatable object, every symbol but the libretro API
# is made local, and those are renamed sn_retro_*. bsnes's own libraries (nall, lzma, SameBoy) stay out of the
# frontend's way.
#
# BSNES_COMPILER: a host clang++ instead of the PS5 one, to try the build and the packing on a PC.
# BSNES_REFERENCE=1 (with BSNES_COMPILER): bsnes as it is, with only the patches it needs to run here (0001, the
# coprocessor firmware lookup; 0002, libco) and none of CycleStation's others, into build/bsnes-host-reference: what
# tools/test-snes-accuracy.py --compare checks CycleStation's against, frame by frame.

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
bs=${BSNES_SOURCE:-$root/third_party/bsnes}
out="$root/build/bsnes-ps5"
[[ -z ${BSNES_COMPILER:-} ]] || out="$root/build/bsnes-host"
[[ -z ${BSNES_REFERENCE:-} || -z ${BSNES_COMPILER:-} ]] || out="$root/build/bsnes-host-reference"
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}

[[ -f $bs/bsnes/target-libretro/libretro.cpp && -f $bs/nall/GNUmakefile && -f $bs/libco/libco.c ]] || {
    echo "bsnes source missing in $bs: clone it there (git clone https://github.com/bsnes-emu/bsnes third_party/bsnes) or set BSNES_SOURCE" >&2
    exit 2
}

llvm=$(dirname "$(command -v llvm-ar-18 || command -v llvm-ar)")
ar="$llvm/llvm-ar-18"; [[ -x $ar ]] || ar="$llvm/llvm-ar"
objcopy="$llvm/llvm-objcopy-18"; [[ -x $objcopy ]] || objcopy="$llvm/llvm-objcopy"
nm="$llvm/llvm-nm-18"; [[ -x $nm ]] || nm="$llvm/llvm-nm"
lld=$(command -v ld.lld-18 || command -v ld.lld)

mkdir -p "$out"
# the compiler, under a name with "clang++" in it: nall's makefile gives clang its own flags (-fno-strict-aliasing
# -fwrapv) only then. Written only when it changes (make rebuilds what depends on nothing of it, but keep it still).
wrapper="$out/ps5-clang++"
if [[ -z ${BSNES_COMPILER:-} ]]; then
    sdk="${PS5_PAYLOAD_SDK:-$root/.deps/native/ps5-payload-sdk}"
    [[ -d $sdk ]] || bash "$root/tools/setup-native-dependencies.sh" >/dev/null
    export PS5_PAYLOAD_SDK=$sdk USE_CCACHE=0
    # the PS5's clang turns exceptions and RTTI off by default; nall uses both (as Ymir does: tools/build-ymir.sh)
    script=$(printf '#!/bin/sh\nexec sh %q -march=znver2 -mtune=znver2 -ffunction-sections -fdata-sections -g0 -fexceptions -frtti "$@"\n' \
        "$root/tooling/prospero-clang18")
else
    script=$(printf '#!/bin/sh\nexec %q -ffunction-sections -fdata-sections -g0 %s "$@"\n' "$BSNES_COMPILER" "${BSNES_EXTRA_FLAGS:-}")
fi
[[ -f $wrapper && $(cat "$wrapper") == "$script" ]] || { printf '%s\n' "$script" >"$wrapper"; chmod +x "$wrapper"; }

# A copy of the source to build in: bsnes's makefile writes its objects next to its sources (the times kept, so make
# rebuilds only what changed in the checkout).
version=$(git -C "$bs" describe --tags --always 2>/dev/null || echo unknown)
src="$out/src"
mkdir -p "$src"
# CycleStation's changes (cores/bsnes/patches): the coprocessor firmware lookup of bsnes's own front end in its libretro
# one, and libco's context switch assembled into the text section. The files they change are patched aside and copied
# in only when the result changes, so nothing is recompiled for nothing.
patches=("$root"/cores/bsnes/patches/*.patch)
[[ -z ${BSNES_REFERENCE:-} ]] || patches=("$root"/cores/bsnes/patches/000[12]-*.patch)
mapfile -t patched_files < <(sed -n 's#^+++ b/\([^[:space:]]*\).*#\1#p' "${patches[@]}" | sort -u)
excludes=()
for f in "${patched_files[@]}"; do excludes+=("--exclude=./$f"); done
(cd "$bs" && tar --exclude=.git --exclude='bsnes/obj/*' --exclude='bsnes/out/*' "${excludes[@]}" -cf - .) | tar -xf - -C "$src"
patched="$out/patched"
rm -rf "$patched"
for f in "${patched_files[@]}"; do
    mkdir -p "$patched/$(dirname "$f")"
    cp "$bs/$f" "$patched/$f"
done
for p in "${patches[@]}"; do
    patch -s -p1 -d "$patched" <"$p" || { echo "$(basename "$p") doesn't apply to this bsnes ($version)" >&2; exit 1; }
done
for f in "${patched_files[@]}"; do
    cmp -s "$patched/$f" "$src/$f" || cp "$patched/$f" "$src/$f"
done
make_args=(-C "$src/bsnes" target=libretro binary=library local=false openmp=false "compiler=$wrapper")
# bsnes's makefile doesn't follow headers, so a change to the patches (one may change a header, as 0006 does) builds
# everything again, as a change of compiler or flags does
stamp="$version $( { printf '%s ' "${make_args[@]:2}"; cat "$wrapper" "${patches[@]}"; } | sha256sum | cut -c1-16)"
if [[ ! -f $src/.stamp || $(cat "$src/.stamp") != "$stamp" ]]; then
    rm -rf "$src/bsnes/obj"
    mkdir -p "$src/bsnes/obj"
    echo "$stamp" >"$src/.stamp"
fi
mkdir -p "$src/bsnes/obj" "$src/bsnes/out"

# the objects its libretro target links, as its makefile lists them (only those are built: not its link step)
mapfile -t objects < <(make -n "${make_args[@]}" all 2>/dev/null | grep -oE ' obj/[A-Za-z0-9_-]+\.o' | sort -u | sed 's/^ //')
(( ${#objects[@]} > 20 )) || { echo "couldn't read bsnes's object list from its makefile" >&2; exit 1; }

echo "==> [bsnes] building $version (${#objects[@]} objects, $jobs jobs)"
make -j"$jobs" "${make_args[@]}" "${objects[@]}" >"$out/make.log" 2>&1 || {
    grep -E "error|Error" "$out/make.log" | head -n 20 >&2
    echo "compiling bsnes failed (all of it: $out/make.log)" >&2
    exit 1
}

echo "==> [bsnes] isolating its symbols"
work="$out/isolate"
rm -rf "$work"
mkdir -p "$work"
"$lld" -r -o "$work/bsnes.o" "${objects[@]/#/$src/bsnes/}"
"$nm" --defined-only --extern-only "$work/bsnes.o" | awk '{print $NF}' | grep -E '^retro_' | sort -u >"$work/api.txt"
grep -q '^retro_run$' "$work/api.txt" || { echo "no retro_* symbols in bsnes's libretro core" >&2; exit 1; }
sed 's/.*/& sn_&/' "$work/api.txt" >"$work/rename.txt"
"$objcopy" --keep-global-symbols="$work/api.txt" "$work/bsnes.o" "$work/bsnes-local.o"
"$objcopy" --redefine-syms="$work/rename.txt" "$work/bsnes-local.o" "$work/bsnes-ps5.o"
rm -f "$out/libbsnes.a"
"$ar" rcs "$out/libbsnes.a" "$work/bsnes-ps5.o"
echo "==> [bsnes] $(grep -c '^retro_' "$work/api.txt") libretro functions as sn_retro_*"
echo "==> [bsnes] $out/libbsnes.a"
