#!/usr/bin/env bash
# TurboStation - builds Geargrafx (the PC Engine / TurboGrafx-16 emulator by Ignacio Sanchez, GPL-3.0) and its own
# libretro core for the PS5 as one static archive, packed the way tools/build-ymir.sh packs Ymir.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/build-geargrafx.sh   -> build/geargrafx-ps5/libgeargrafx.a
#
# Sources:
#   GEARGRAFX_SOURCE  a checkout of Geargrafx (default third_party/geargrafx), e.g.
#                     git clone https://github.com/drhelius/Geargrafx third_party/geargrafx
#                     Its libretro core (platforms/libretro) is built as its Makefile.common lists it, unchanged.
#
# The archive is self-contained: every object is linked into one relocatable object, every symbol but the libretro
# API (and the libchdr calls src/ra/chd_reader.c makes) is made local, and those are renamed gg_retro_* and gg_chd_*.
# Geargrafx's own libchdr, miniz, lzma and the rest so stay out of the frontend's way.
#
# GEARGRAFX_COMPILER: a host clang instead of the PS5 one, to try the build and the packing on a PC.

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
gg=${GEARGRAFX_SOURCE:-$root/third_party/geargrafx}
out="$root/build/geargrafx-ps5"
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}

[[ -f $gg/platforms/libretro/Makefile.common && -f $gg/src/geargrafx_core.cpp ]] || {
    echo "Geargrafx source missing in $gg: clone it there (git clone https://github.com/drhelius/Geargrafx third_party/geargrafx) or set GEARGRAFX_SOURCE" >&2
    exit 2
}
core_dir="$gg/platforms/libretro"
deps_dir="$gg/platforms/shared/dependencies"
source_dir="$gg/src"

# The sources, as platforms/libretro/Makefile.common lists them ($(CORE_DIR), $(SOURCE_DIR), $(DEPS_DIR))
mapfile -t sources < <(sed -n 's/\\$//; s/^[A-Z_]*[ :]*=[ ]*//; s/^[ \t]*//; s/[ \t]*$//; /\.c\(pp\)\?$/p' "$core_dir/Makefile.common" |
    sed "s#\$(CORE_DIR)#$core_dir#; s#\$(SOURCE_DIR)#$source_dir#; s#\$(DEPS_DIR)#$deps_dir#" | awk 'NF')
(( ${#sources[@]} > 20 )) || { echo "couldn't read the source list from $core_dir/Makefile.common" >&2; exit 1; }
for s in "${sources[@]}"; do
    [[ -f $s ]] || { echo "Geargrafx's Makefile.common lists $s, which isn't there" >&2; exit 1; }
done

if [[ -z ${GEARGRAFX_COMPILER:-} ]]; then
    sdk="${PS5_PAYLOAD_SDK:-$root/.deps/native/ps5-payload-sdk}"
    [[ -d $sdk ]] || bash "$root/tools/setup-native-dependencies.sh" >/dev/null
    export PS5_PAYLOAD_SDK=$sdk USE_CCACHE=0
    cc=(sh "$root/tooling/prospero-clang18")
else
    cc=("$GEARGRAFX_COMPILER")
fi
llvm=$(dirname "$(command -v llvm-ar-18 || command -v llvm-ar)")
ar="$llvm/llvm-ar-18"; [[ -x $ar ]] || ar="$llvm/llvm-ar"
objcopy="$llvm/llvm-objcopy-18"; [[ -x $objcopy ]] || objcopy="$llvm/llvm-objcopy"
nm="$llvm/llvm-nm-18"; [[ -x $nm ]] || nm="$llvm/llvm-nm"
lld=$(command -v ld.lld-18 || command -v ld.lld)

# Geargrafx's libretro Makefile's flags (no disassembler or VGM recorder, no exceptions or RTTI), for the PS5's CPU.
# -DZSTD_TRACE=0: as for SwanStation and Ymir, zstd's weak tracing hooks are not in the title's import table.
version=$(git -C "$gg" describe --tags --always 2>/dev/null || echo unknown)
common=(-O3 -DNDEBUG -fPIC -ffunction-sections -fdata-sections -march=znver2 -mtune=znver2 -DZSTD_TRACE=0
    -DGG_DISABLE_DISASSEMBLER -DGG_DISABLE_VGMRECORDER -D__LIBRETRO__ -DZ7_ST -DZSTD_DISABLE_ASM
    "-DEMULATOR_BUILD=\"$version\""
    -I"$core_dir" -I"$source_dir" -I"$deps_dir/minivorbis" -I"$deps_dir/miniz" -I"$deps_dir/json" -I"$deps_dir/qon"
    -I"$deps_dir/libchdr/include" -I"$deps_dir/zstd" -I"$deps_dir/lzma/include")

mkdir -p "$out/obj"
stamp="$version $(printf '%s ' "${common[@]}" "${cc[@]}" | sha256sum | cut -c1-16)"
if [[ ! -f $out/obj/.stamp || $(cat "$out/obj/.stamp") != "$stamp" ]]; then
    rm -rf "$out/obj"
    mkdir -p "$out/obj"
    echo "$stamp" >"$out/obj/.stamp"
fi

echo "==> [geargrafx] building $version (${#sources[@]} files, $jobs jobs)"
compile() {
    local src=$1 obj=$2
    if [[ $src == *.cpp ]]; then
        "${cc[@]}" "${common[@]}" -std=c++11 -fno-exceptions -fno-rtti -c "$src" -o "$obj"
    else
        # the dependencies are built quietly, as Geargrafx's Makefile builds them (-w)
        "${cc[@]}" "${common[@]}" -std=gnu99 -w -c "$src" -o "$obj"
    fi
}
objects=()
pids=()
for src in "${sources[@]}"; do
    rel=${src#"$gg/"}
    obj="$out/obj/${rel//\//_}.o"
    objects+=("$obj")
    if [[ ! -f $obj || $src -nt $obj ]]; then
        compile "$src" "$obj" &
        pids+=($!)
        if (( ${#pids[@]} >= jobs )); then
            wait "${pids[0]}" || { echo "compiling Geargrafx failed" >&2; exit 1; }
            pids=("${pids[@]:1}")
        fi
    fi
done
for pid in "${pids[@]}"; do
    wait "$pid" || { echo "compiling Geargrafx failed" >&2; exit 1; }
done

echo "==> [geargrafx] isolating its symbols"
work="$out/isolate"
rm -rf "$work"
mkdir -p "$work"
"$lld" -r -o "$work/geargrafx.o" "${objects[@]}"
# The libretro API, and the libchdr calls src/ra/chd_reader.c makes (as Ymir's archive exports them).
"$nm" --defined-only --extern-only "$work/geargrafx.o" | awk '{print $NF}' |
    grep -E '^(retro_|chd_(open|close|read|get_header|get_metadata)$)' | sort -u >"$work/api.txt"
grep -q '^retro_run$' "$work/api.txt" || { echo "no retro_* symbols in Geargrafx's libretro core" >&2; exit 1; }
sed 's/.*/& gg_&/' "$work/api.txt" >"$work/rename.txt"
for f in chd_open chd_close chd_read chd_get_header chd_get_metadata; do
    grep -qx "$f" "$work/api.txt" || { echo "Geargrafx's archive has no $f for the achievements' CHD reader" >&2; exit 1; }
done
"$objcopy" --keep-global-symbols="$work/api.txt" "$work/geargrafx.o" "$work/geargrafx-local.o"
"$objcopy" --redefine-syms="$work/rename.txt" "$work/geargrafx-local.o" "$work/geargrafx-ps5.o"
rm -f "$out/libgeargrafx.a"
"$ar" rcs "$out/libgeargrafx.a" "$work/geargrafx-ps5.o"
# The headers of the libchdr inside: the frontend compiles against these (Makefile, SwanStationPS5_CHDR_INCLUDE).
rm -rf "$out/include"
mkdir -p "$out/include"
cp -r "$deps_dir/libchdr/include/libchdr" "$out/include/"
echo "==> [geargrafx] $(grep -c '^retro_' "$work/api.txt") libretro functions as gg_retro_*, libchdr as gg_chd_*"
echo "==> [geargrafx] $out/libgeargrafx.a"
