#!/usr/bin/env bash
# MegaStation - builds BlastEm (the Mega Drive / Genesis and Sega CD emulator by Michael Pavone, GPL-3.0-or-later) and
# its libretro core for the PS5 as one static archive, packed the way tools/build-geargrafx.sh packs Geargrafx.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/build-blastem.sh   -> build/blastem-ps5/libblastem.a
#
# Sources:
#   BLASTEM_SOURCE  a checkout of libretro's BlastEm (default third_party/blastem), e.g.
#                   git clone https://github.com/libretro/blastem third_party/blastem
#                   It tracks BlastEm's own repository (retrodev.com, Mercurial) with the libretro core's fixes: the
#                   Sega CD's backup RAM, its BIOS from the system folder. Built by its own Makefile, unchanged.
#
# The 68000 and Z80 are BlastEm's generated interpreters (NEW_CORE, the cores its ARM, Android and iOS builds use), not
# its x86 recompilers: those write code into memory mapped writable and executable, which an app can't count on having
# on the PS5. cpu_dsl.py writes them at build time (python3).
#
# The archive is self-contained: every object is linked into one relocatable object, every symbol but the libretro API
# (and the libchdr calls src/ra/chd_reader.c makes) is made local, and those are renamed md_retro_* and md_chd_*.
# BlastEm's own zlib, libchdr and lzma so stay out of the frontend's way.
#
# BLASTEM_COMPILER: a host clang instead of the PS5 one, to try the build and the packing on a PC.

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
be=${BLASTEM_SOURCE:-$root/third_party/blastem}
out="$root/build/blastem-ps5"
[[ -z ${BLASTEM_COMPILER:-} ]] || out="$root/build/blastem-host"
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}

[[ -f $be/libblastem.c && -f $be/Makefile && -f $be/m68k.cpu ]] || {
    echo "BlastEm source missing in $be: clone it there (git clone https://github.com/libretro/blastem third_party/blastem) or set BLASTEM_SOURCE" >&2
    exit 2
}
command -v python3 >/dev/null || { echo "python3 is needed: BlastEm generates its CPU cores with it" >&2; exit 2; }

if [[ -z ${BLASTEM_COMPILER:-} ]]; then
    sdk="${PS5_PAYLOAD_SDK:-$root/.deps/native/ps5-payload-sdk}"
    [[ -d $sdk ]] || bash "$root/tools/setup-native-dependencies.sh" >/dev/null
    export PS5_PAYLOAD_SDK=$sdk USE_CCACHE=0
    # The PS5's libc is FreeBSD's, whose headers glibc's sources lean on in a few places: htobe64 and the rest of glibc's
    # <endian.h> are in <sys/endian.h> (MegaWiFi), and <ifaddrs.h> doesn't bring in <sys/socket.h> (net.c). A header
    # put in front of every file, so BlastEm's own stay as they are.
    # (written only when it changes: every object depends on it)
    mkdir -p "$out"
    compat=$(printf '%s\n' '/* tools/build-blastem.sh: glibc-isms for the PS5 (FreeBSD) headers */' '#include <sys/types.h>' \
        '#include <sys/endian.h>' '#include <sys/socket.h>')
    [[ -f $out/ps5-compat.h && $(cat "$out/ps5-compat.h") == "$compat" ]] || printf '%s\n' "$compat" >"$out/ps5-compat.h"
    cc="sh $root/tooling/prospero-clang18 -include $out/ps5-compat.h"
else
    cc=$BLASTEM_COMPILER
fi
llvm=$(dirname "$(command -v llvm-ar-18 || command -v llvm-ar)")
ar="$llvm/llvm-ar-18"; [[ -x $ar ]] || ar="$llvm/llvm-ar"
objcopy="$llvm/llvm-objcopy-18"; [[ -x $objcopy ]] || objcopy="$llvm/llvm-objcopy"
nm="$llvm/llvm-nm-18"; [[ -x $nm ]] || nm="$llvm/llvm-nm"
lld=$(command -v ld.lld-18 || command -v ld.lld)

# A copy of the source to build in: BlastEm's Makefile writes its objects and generated cores next to its sources.
version=$(git -C "$be" describe --tags --always 2>/dev/null || echo unknown)
src="$out/src"
mkdir -p "$src"
# (the files keep their times, so make rebuilds only what changed in the checkout)
# MegaStation's changes (cores/blastem/patches: the Menacer and the Justifier) are made to copies of the files they
# change, copied in only when the result changes, so nothing is recompiled for nothing.
patches=()
[[ -d $root/cores/blastem/patches ]] && patches=("$root"/cores/blastem/patches/*.patch)
patched_files=()
(( ${#patches[@]} )) && mapfile -t patched_files < <(sed -n 's#^+++ b/\([^[:space:]]*\).*#\1#p' "${patches[@]}" | sort -u)
excludes=()
for f in "${patched_files[@]}"; do excludes+=("--exclude=./$f"); done
(cd "$be" && tar --exclude=.git --exclude=obj --exclude='*.o' --exclude='*.a' "${excludes[@]}" -cf - .) | tar -xf - -C "$src"
patched="$out/patched"
rm -rf "$patched"
for f in "${patched_files[@]}"; do
    mkdir -p "$patched/$(dirname "$f")"
    cp "$be/$f" "$patched/$f"
done
for p in "${patches[@]}"; do
    patch -s -p1 -d "$patched" <"$p" || { echo "$(basename "$p") doesn't apply to this BlastEm ($version)" >&2; exit 1; }
done
for f in "${patched_files[@]}"; do
    cmp -s "$patched/$f" "$src/$f" || cp "$patched/$f" "$src/$f"
done

# Its Makefile's flags for the libretro archive (-std=gnu99, -DIS_LIB, the bundled zlib), without LTO (the objects are
# linked into one below), and CPU=ps5: not x86 to its Makefile, which so builds the generated cores. The Makefile sets
# CFLAGS itself, so ours ride along with the compiler: the PS5's CPU, sections to drop what isn't called.
cflags="-ffunction-sections -fdata-sections -march=znver2 -mtune=znver2 -DNDEBUG -Wno-everything"
make_args=(OS=Linux CPU=ps5 NOLTO=1 "CC=$cc $cflags" "AR=$ar" PYTHON=python3 "OPT=-O2")
# (the patches too: a header they change, vdp.h or io.h, is in many objects)
stamp="$version $( { printf '%s ' "${make_args[@]}"; cat "${patches[@]}" /dev/null; } | sha256sum | cut -c1-16)"
if [[ ! -f $src/.stamp || $(cat "$src/.stamp") != "$stamp" ]]; then
    rm -rf "$src/obj" "$src/libblastem.a"
    echo "$stamp" >"$src/.stamp"
fi

echo "==> [blastem] building $version ($jobs jobs)"
make -C "$src" -j"$jobs" --no-print-directory "${make_args[@]}" libblastem.a >"$out/make.log" 2>&1 || {
    tail -n 30 "$out/make.log" >&2
    echo "compiling BlastEm failed (all of it: $out/make.log)" >&2
    exit 1
}

echo "==> [blastem] isolating its symbols"
work="$out/isolate"
rm -rf "$work"
mkdir -p "$work"
"$lld" -r -o "$work/blastem.o" --whole-archive "$src/libblastem.a"
# Neither recompiler may be in: they would ask for memory that is writable and executable at once.
if "$nm" --undefined-only "$work/blastem.o" | grep -qE ' (mmap|mprotect)$' &&
    "$nm" --defined-only "$work/blastem.o" | grep -qE ' T (translate_m68k|translate_z80inst)$'; then
    echo "BlastEm was built with its x86 recompilers (NEW_CORE didn't take)" >&2
    exit 1
fi
# The libretro API, and the libchdr calls src/ra/chd_reader.c makes (as Geargrafx's archive exports them).
"$nm" --defined-only --extern-only "$work/blastem.o" | awk '{print $NF}' |
    grep -E '^(retro_|chd_(open|close|read|get_header|get_metadata)$)' | sort -u >"$work/api.txt"
grep -q '^retro_run$' "$work/api.txt" || { echo "no retro_* symbols in BlastEm's libretro core" >&2; exit 1; }
for f in chd_open chd_close chd_read chd_get_header chd_get_metadata; do
    grep -qx "$f" "$work/api.txt" || { echo "BlastEm's archive has no $f for the achievements' CHD reader" >&2; exit 1; }
done
sed 's/.*/& md_&/' "$work/api.txt" >"$work/rename.txt"
"$objcopy" --keep-global-symbols="$work/api.txt" "$work/blastem.o" "$work/blastem-local.o"
"$objcopy" --redefine-syms="$work/rename.txt" "$work/blastem-local.o" "$work/blastem-ps5.o"
rm -f "$out/libblastem.a"
"$ar" rcs "$out/libblastem.a" "$work/blastem-ps5.o"
# The headers of the libchdr inside: the frontend compiles against these (Makefile, SwanStationPS5_CHDR_INCLUDE).
rm -rf "$out/include"
mkdir -p "$out/include"
cp -r "$be/libchdr/include/libchdr" "$out/include/"
echo "==> [blastem] $(grep -c '^retro_' "$work/api.txt") libretro functions as md_retro_*, libchdr as md_chd_*"
echo "==> [blastem] $out/libblastem.a"
