#!/usr/bin/env bash
# OdinStation - builds Odin (the SEGA Hikaru and Gaelco arcade emulator by Reda Cherif-Touil, GPL-3.0-or-later) and
# OdinStation's libretro core for it (cores/odin/odin_libretro.cpp) for the PS5 as one static archive, packed the way
# tools/build-geargrafx.sh packs Geargrafx.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/build-odin.sh   -> build/odin-ps5/libodin.a
#
# Sources:
#   ODIN_SOURCE  a checkout of Odin (default third_party/odin, a submodule) with its 3rdparty/jansson submodule:
#                git submodule update --init third_party/odin && git -C third_party/odin submodule update --init 3rdparty/jansson
#
# What goes in: Odin's machine code (src/odin/machine, src/odin/common), the few files of its desktop program the game
# list and the ROM loader need (host/app/games, rom_files, zip_crc, user_files; host/input/roles, sockets), its
# miniz, LZMA SDK and jansson, and the core. Odin's SDL host, menus and OpenGL/Vulkan renderers stay out.
#
# The archive is self-contained: every object is linked into one relocatable object, every symbol but the libretro
# API is made local, and those are renamed odin_retro_*.
#
# ODIN_COMPILER: a host clang++ instead of the PS5 one, to try the build and the packing on a PC (tools/test-odin.sh).

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
odin=${ODIN_SOURCE:-$root/third_party/odin}
out=${ODIN_OUT:-$root/build/odin-ps5}
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}

[[ -f $odin/src/odin/machine/boards/gaelco3d/gaelco3d.cpp && -f $odin/odin-games.json ]] || {
    echo "Odin's source missing in $odin: git submodule update --init third_party/odin, or set ODIN_SOURCE" >&2
    exit 2
}
jansson="$odin/3rdparty/jansson/src"
[[ -f $jansson/jansson_config.h.in ]] || {
    echo "Odin's jansson missing: git -C $odin submodule update --init 3rdparty/jansson" >&2
    exit 2
}

if [[ -z ${ODIN_COMPILER:-} ]]; then
    sdk="${PS5_PAYLOAD_SDK:-$root/.deps/native/ps5-payload-sdk}"
    [[ -d $sdk ]] || bash "$root/tools/setup-native-dependencies.sh" >/dev/null
    export PS5_PAYLOAD_SDK=$sdk USE_CCACHE=0
    cxx=(sh "$root/tooling/prospero-clang18")
    cc=(sh "$root/tooling/prospero-clang18")
else
    cxx=("$ODIN_COMPILER")
    cc=("${ODIN_C_COMPILER:-clang-18}")
fi
llvm=$(dirname "$(command -v llvm-ar-18 || command -v llvm-ar)")
ar="$llvm/llvm-ar-18"; [[ -x $ar ]] || ar="$llvm/llvm-ar"
objcopy="$llvm/llvm-objcopy-18"; [[ -x $objcopy ]] || objcopy="$llvm/llvm-objcopy"
nm="$llvm/llvm-nm-18"; [[ -x $nm ]] || nm="$llvm/llvm-nm"
lld=$(command -v ld.lld-18 || command -v ld.lld)

# The sources
mapfile -t sources < <(
    cd "$odin/src" && find odin/machine odin/common -name '*.cpp' | sort | sed "s#^#$odin/src/#"
    for f in host/app/games.cpp host/app/rom_files.cpp host/app/zip_crc.cpp host/app/user_files.cpp \
        host/input/roles.cpp host/input/sockets.cpp; do echo "$odin/src/odin/$f"; done
    echo "$odin/src/miniz/miniz.c"
    find "$odin/src/lzma" -name '*.c' | sort
    # jansson without dtoa.c (DTOA_ENABLED=0, as its CMake's USE_DTOA=OFF): it calls __flt_rounds, which the PS5's
    # libc lacks, and Odin only reads its game list
    find "$jansson" -name '*.c' ! -name dtoa.c | sort
    echo "$root/cores/odin/odin_libretro.cpp")
for s in "${sources[@]}"; do
    [[ -f $s ]] || { echo "missing source $s" >&2; exit 1; }
done

# OdinStation's changes to Odin's own files (cores/odin/patches/*.patch, paths from the top of Odin's tree): the files
# a patch touches are copied to $out/patched, patched there and built from there; the submodule stays as it is
patched="$out/patched"
rm -rf "$patched"
for p in "$root"/cores/odin/patches/*.patch; do
    [[ -f $p ]] || continue
    while read -r f; do
        mkdir -p "$patched/$(dirname "$f")"
        [[ -f $patched/$f ]] || cp "$odin/$f" "$patched/$f"
    done < <(sed -n 's#^+++ b/\([^[:space:]]*\).*#\1#p' "$p")
    patch -s -p1 -d "$patched" <"$p" || { echo "patch $p does not apply to $odin" >&2; exit 1; }
done
for i in "${!sources[@]}"; do
    rel=${sources[$i]#"$odin/"}
    [[ -f $patched/$rel ]] && sources[$i]="$patched/$rel"
done

# jansson's configuration header, as its CMake would write it for a 64-bit clang
mkdir -p "$out/include"
sed -e 's/@json_inline@/inline/' -e 's/@json_have_long_long@/1/' -e 's/@json_have_localeconv@/0/' \
    -e 's/@json_have_atomic_builtins@/1/' -e 's/@json_have_sync_builtins@/1/' -e 's/@json_initial_hashtable_order@/3/' \
    "$jansson/jansson_config.h.in" >"$out/include/jansson_config.h"
cp "$jansson/jansson.h" "$out/include/" 2>/dev/null || true

# Odin's own flags (CMakeLists.txt: -O3 -fomit-frame-pointer -fno-stack-protector, C++20), for the PS5's CPU (Zen 2)
# in place of -march=native. ODIN_HOST_X86_64 is set by the compiler (host_code.hpp): Odin writes x86-64 code at run
# time for the SH-4, ARM7, PMX1 and TMS320C82 (not for the Gaelco 3D board's CPUs).
version=$(git -C "$odin" describe --tags --always 2>/dev/null || echo unknown)
libretro_include=${LIBRETRO_INCLUDE:-$root/third_party/swanstation/dep/libretro-common/include}
common=(-O3 -DNDEBUG -fPIC -ffunction-sections -fdata-sections -fomit-frame-pointer -fno-stack-protector
    -march=znver2 -mtune=znver2 -DHAVE_STDINT_H -DDTOA_ENABLED=0 -DZ7_ST
    "-DODIN_CORE_VERSION=\"$version\""
    -I"$odin/src" -I"$odin/src/miniz" -I"$odin/src/lzma" -I"$out/include" -I"$jansson" -I"$libretro_include")

mkdir -p "$out/obj"
stamp="$version $( (printf '%s ' "${common[@]}" "${cxx[@]}"; cat "$root/cores/odin/ps5_exec_shim.h" "$root"/cores/odin/patches/*.patch 2>/dev/null) | sha256sum | cut -c1-16)"
if [[ ! -f $out/obj/.stamp || $(cat "$out/obj/.stamp") != "$stamp" ]]; then
    rm -rf "$out/obj"
    mkdir -p "$out/obj"
    echo "$stamp" >"$out/obj/.stamp"
fi

echo "==> [odin] building $version (${#sources[@]} files, $jobs jobs)"
compile() {
    local src=$1 obj=$2
    if [[ $src == *.cpp ]]; then
        # The SH-4 asks the CPU whether it has FMA (__builtin_cpu_supports): compiler-rt's CPU model, which the PS5's
        # libraries lack. Zen 2 has FMA, so the answer is given here.
        local extra=()
        [[ $src == */sh4_ops.cpp && -z ${ODIN_COMPILER:-} ]] &&
            extra=('-D__builtin_cpu_init()=((void)0)' '-D__builtin_cpu_supports(feature)=1')
        # Odin's code generation (the TMS320C82's, Rolling Extreme) maps its code with execute, which the PS5 refuses:
        # the platform layer's executable memory instead (cores/odin/ps5_exec_shim.h)
        [[ $src == */machine/core/host_code.cpp && -z ${ODIN_COMPILER:-} ]] &&
            extra=(-include "$root/cores/odin/ps5_exec_shim.h" -I"$PS5_PAYLOAD_SDK/target/include")
        "${cxx[@]}" "${common[@]}" "${extra[@]}" -std=c++20 -c "$src" -o "$obj"
    else
        # miniz takes its CRC-32 from Odin's zip_crc.cpp (Odin's CMakeLists.txt: USE_EXTERNAL_MZCRC)
        local extra=()
        [[ $src == */miniz.c ]] && extra=(-DUSE_EXTERNAL_MZCRC)
        "${cc[@]}" "${common[@]}" "${extra[@]}" -std=gnu11 -w -c "$src" -o "$obj"
    fi
}
objects=()
pids=()
for src in "${sources[@]}"; do
    rel=${src#"$root/"}
    obj="$out/obj/${rel//\//_}.o"
    objects+=("$obj")
    if [[ ! -f $obj || $src -nt $obj ]]; then
        compile "$src" "$obj" &
        pids+=($!)
        if (( ${#pids[@]} >= jobs )); then
            wait "${pids[0]}" || { echo "compiling Odin failed" >&2; exit 1; }
            pids=("${pids[@]:1}")
        fi
    fi
done
for pid in "${pids[@]}"; do
    wait "$pid" || { echo "compiling Odin failed" >&2; exit 1; }
done

echo "==> [odin] isolating its symbols"
work="$out/isolate"
rm -rf "$work"
mkdir -p "$work"
"$lld" -r -o "$work/odin.o" "${objects[@]}"
"$nm" --defined-only --extern-only "$work/odin.o" | awk '{print $NF}' | grep -E '^retro_' | sort -u >"$work/api.txt"
grep -q '^retro_run$' "$work/api.txt" || { echo "no retro_* symbols in Odin's core" >&2; exit 1; }
sed 's/.*/& odin_&/' "$work/api.txt" >"$work/rename.txt"
"$objcopy" --keep-global-symbols="$work/api.txt" "$work/odin.o" "$work/odin-local.o"
"$objcopy" --redefine-syms="$work/rename.txt" "$work/odin-local.o" "$work/odin-ps5.o"
rm -f "$out/libodin.a"
"$ar" rcs "$out/libodin.a" "$work/odin-ps5.o"
# What the archive still needs from the C/C++ libraries: the PS5's libc and libc++ must have each of these
"$nm" --undefined-only "$work/odin-ps5.o" | awk '{print $NF}' | sort -u >"$out/undefined.txt"
echo "==> [odin] $(grep -c '^retro_' "$work/api.txt") libretro functions as odin_retro_*; $(wc -l <"$out/undefined.txt") symbols from the libraries ($out/undefined.txt)"
# Odin's game list, among the app's assets (the Makefile's APP_ASSETS_OVERLAY; .gitignore keeps it out of git)
mkdir -p "$root/systems/odin/assets"
cp "$odin/odin-games.json" "$root/systems/odin/assets/odin-games.json"
echo "==> [odin] $out/libodin.a"
