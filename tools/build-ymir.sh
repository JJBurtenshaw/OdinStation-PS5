#!/usr/bin/env bash
# YmirStation - builds Ymir (the Sega Saturn emulator, GPL-3.0) and its libretro adapter for the PS5 as one static
# archive, packed the way tools/build-swanstation.sh packs SwanStation.
# SPDX-License-Identifier: GPL-3.0-or-later
#
#   tools/build-ymir.sh   -> build/ymir-ps5/libymir.a
#
# Sources:
#   YMIR_SOURCE   a checkout of mainline Ymir with its submodules (default third_party/ymir), e.g.
#                 git clone --recursive https://github.com/ymir-emu/Ymir third_party/ymir
#                 It is built from a copy with tools/ymir-mainline-ps5.patch, the few changes the PS5 needs (no iconv,
#                 its own thread names), tools/ymir-mainline-fixes.patch, fixes to the emulation (each skipped once
#                 mainline has it), and with the mainline commits in tools/ymir-mainline-reverts.txt undone; the
#                 checkout itself is left as it is. A YmirPS5 checkout, which has its own
#                 PS5 changes, is built as it is.
#   cereal        Ymir's save states are written with cereal 1.3.2's headers: downloaded once into third_party/cereal
#                 (checked against a known hash), or CEREAL_INCLUDE.
#   libretro.h    from SwanStation's libretro-common, as the frontend uses it.
#
# The archive is self-contained like SwanStation's: every object is linked into one relocatable object, every symbol
# but the libretro API is made local, and the API is renamed to ymir_retro_*. Ymir's own copies of libchdr, zstd, fmt
# and the rest so stay out of the frontend's way.

set -euo pipefail
root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
ymir=${YMIR_SOURCE:-$root/third_party/ymir}
out="$root/build/ymir-ps5"
jobs=${BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}
libretro_include="$root/third_party/swanstation/dep/libretro-common/include"

[[ -f $ymir/libs/ymir-core/CMakeLists.txt ]] || {
    echo "Ymir source missing in $ymir: clone it there (git clone --recursive https://github.com/ymir-emu/Ymir third_party/ymir) or set YMIR_SOURCE" >&2
    exit 2
}
for sub in vendor/fmt vendor/mio vendor/concurrentqueue/concurrentqueue vendor/xxHash/xxHash vendor/libchdr/libchdr vendor/stb/stb; do
    [[ -n $(ls -A "$ymir/$sub" 2>/dev/null) ]] || {
        echo "Ymir's $sub is empty: run 'git -C $ymir submodule update --init --recursive vendor/fmt vendor/mio vendor/concurrentqueue vendor/xxHash vendor/libchdr vendor/stb'" >&2
        exit 2
    }
done
[[ -f $libretro_include/libretro.h ]] || {
    echo "libretro.h missing: run 'git submodule update --init --recursive third_party/swanstation'" >&2
    exit 2
}

# cereal 1.3.2.
cereal_include=${CEREAL_INCLUDE:-}
if [[ -z $cereal_include ]]; then
    cereal="$root/third_party/cereal"
    if [[ ! -f $cereal/include/cereal/cereal.hpp ]]; then
        echo "==> [ymir] downloading cereal 1.3.2"
        tmp=$(mktemp)
        curl -fsSL -o "$tmp" https://codeload.github.com/USCiLab/cereal/tar.gz/refs/tags/v1.3.2
        echo "16a7ad9b31ba5880dac55d62b5d6f243c3ebc8d46a3514149e56b5e7ea81f85f  $tmp" | sha256sum --check --strict --quiet
        mkdir -p "$cereal"
        tar -xzf "$tmp" -C "$cereal" --strip-components=1
        rm -f "$tmp"
    fi
    cereal_include="$cereal/include"
fi

# Mainline Ymir: a copy with the PS5 changes (YmirPS5 has its own, in apps/ymir-ps5 and its core), made again when the
# checkout's commit or the patch changes. Git's own data, vcpkg and the tests are left out of the copy.
if [[ ! -d $ymir/apps/ymir-ps5 ]]; then
    patch_file="$root/tools/ymir-mainline-ps5.patch"
    copy="$out/ymir-mainline"
    fixes_file="$root/tools/ymir-mainline-fixes.patch"
    reverts_file="$root/tools/ymir-mainline-reverts.txt"
    stamp="$(git -C "$ymir" rev-parse HEAD 2>/dev/null || echo no-git) $(cat "$patch_file" "$fixes_file" "$reverts_file" | sha256sum | cut -c1-16)"
    if [[ ! -f $copy/.ymirstation-stamp || $(cat "$copy/.ymirstation-stamp") != "$stamp" ]]; then
        echo "==> [ymir] copying mainline Ymir and applying tools/ymir-mainline-ps5.patch"
        rm -rf "$copy"
        mkdir -p "$copy"
        tar -C "$ymir" --exclude=.git --exclude=./vcpkg --exclude=./tests -cf - . | tar -C "$copy" -xf -
        # a repository of its own, so git applies the patch here and not to a repository around the build folder
        (cd "$copy" && git init -q && git apply --whitespace=nowarn "$patch_file") || {
            echo "tools/ymir-mainline-ps5.patch doesn't apply to Ymir $(git -C "$ymir" log -1 --format='%h %ad' --date=short 2>/dev/null):" >&2
            echo "mainline changed those lines; the patch needs updating for it (or check out an earlier commit)" >&2
            exit 1
        }
        # fixes to the emulation (tools/ymir-mainline-fixes.patch): each skipped once mainline has it
        if (cd "$copy" && git apply --check --whitespace=nowarn "$fixes_file" 2>/dev/null); then
            (cd "$copy" && git apply --whitespace=nowarn "$fixes_file")
            echo "==> [ymir] applied tools/ymir-mainline-fixes.patch"
        elif (cd "$copy" && git apply -R --check --whitespace=nowarn "$fixes_file" 2>/dev/null); then
            echo "==> [ymir] tools/ymir-mainline-fixes.patch: already in this Ymir"
        else
            echo "tools/ymir-mainline-fixes.patch doesn't apply to Ymir $(git -C "$ymir" log -1 --format='%h %ad' --date=short 2>/dev/null):" >&2
            echo "mainline changed those lines; the patch needs updating for it" >&2
            exit 1
        fi
        # mainline commits undone (tools/ymir-mainline-reverts.txt): their changes to the core, in reverse
        while read -r commit _; do
            [[ -z $commit || $commit == \#* ]] && continue
            if ! git -C "$ymir" merge-base --is-ancestor "$commit" HEAD 2>/dev/null; then
                continue # this checkout is older than the commit (or isn't a git checkout): nothing to undo
            fi
            if git -C "$ymir" show --format= "$commit" -- libs/ymir-core |
                (cd "$copy" && git apply -R --whitespace=nowarn); then
                echo "==> [ymir] undid $(git -C "$ymir" log -1 --format='%h %s' "$commit")"
            else
                echo "couldn't undo Ymir commit $commit (tools/ymir-mainline-reverts.txt): later commits changed the" >&2
                echo "same lines; the list needs updating for this Ymir" >&2
                exit 1
            fi
        done <"$reverts_file"
        echo "$stamp" >"$copy/.ymirstation-stamp"
    fi
    ymir=$copy
fi

# YMIR_COMPILER: a host clang instead of the PS5 one, to try the build and the packing on a PC.
if [[ -z ${YMIR_COMPILER:-} ]]; then
    sdk="${PS5_PAYLOAD_SDK:-$root/.deps/native/ps5-payload-sdk}"
    [[ -d $sdk ]] || bash "$root/tools/setup-native-dependencies.sh" >/dev/null
    export PS5_PAYLOAD_SDK=$sdk USE_CCACHE=0
fi
llvm=$(dirname "$(command -v llvm-ar-18 || command -v llvm-ar)")
ar="$llvm/llvm-ar-18"; [[ -x $ar ]] || ar="$llvm/llvm-ar"
objcopy="$llvm/llvm-objcopy-18"; [[ -x $objcopy ]] || objcopy="$llvm/llvm-objcopy"
nm="$llvm/llvm-nm-18"; [[ -x $nm ]] || nm="$llvm/llvm-nm"
lld=$(command -v ld.lld-18 || command -v ld.lld)

# The frontend's compiler (tooling/prospero-clang18), as single commands CMake can call. The PS5 target turns
# exceptions and RTTI off; Ymir uses both, as SwanStation does.
mkdir -p "$out/bin"
for name in cc c++; do
    if [[ -n ${YMIR_COMPILER:-} ]]; then
        printf '#!/bin/sh\nexec "%s" "$@"\n' "$YMIR_COMPILER" >"$out/bin/$name"
    else
        printf '#!/bin/sh\nexec sh "%s" "$@"\n' "$root/tooling/prospero-clang18" >"$out/bin/$name"
    fi
    chmod +x "$out/bin/$name"
done
# -DZSTD_TRACE=0: as for SwanStation, zstd's weak tracing hooks (libchdr bundles zstd) are not in the title's import table.
flags="-fPIC -ffunction-sections -fdata-sections -march=znver2 -mtune=znver2 -DZSTD_TRACE=0"

echo "==> [ymir] configuring ($ymir)"
cmake -S "$root/cores/ymir" -B "$out/cmake" -G Ninja \
    -DCMAKE_C_COMPILER="$out/bin/cc" -DCMAKE_CXX_COMPILER="$out/bin/c++" -DCMAKE_AR="$ar" \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags -frtti -fexceptions" \
    -DPS5=ON -DYmir_LIBRARY_ONLY=ON -DYmir_FF_HOST_CD_DRIVES=OFF \
    -DYmir_DEV_BUILD=OFF -DYmir_ENABLE_DEVLOG=OFF -DYmir_ENABLE_IPO=OFF -DYmir_EXTRA_INLINING=ON -DYmir_AVX2=ON \
    -DYMIR_SOURCE="$ymir" -DLIBRETRO_INCLUDE="$libretro_include" -DCEREAL_INCLUDE="$cereal_include" >"$out/configure.log" ||
    { tail -n 40 "$out/configure.log" >&2; echo "configuring Ymir failed: $out/configure.log" >&2; exit 1; }

echo "==> [ymir] building ($jobs jobs)"
cmake --build "$out/cmake" --target ymir_libretro -j "$jobs"

echo "==> [ymir] isolating its symbols"
work="$out/isolate"
rm -rf "$work"
mkdir -p "$work"
mapfile -t deps < <(find "$out/cmake/ymir" -name '*.a' | sort)
# The adapter whole; from the rest only what it needs (one group: the libraries refer to each other).
"$lld" -r -o "$work/ymir.o" --whole-archive "$out/cmake/libymir_libretro.a" --no-whole-archive \
    --start-group "${deps[@]}" --end-group
# The libretro API, and the libchdr calls src/ra/chd_reader.c makes (as SwanStation's archive exports them).
"$nm" --defined-only --extern-only "$work/ymir.o" | awk '{print $NF}' |
    grep -E '^(retro_|chd_(open|close|read|get_header|get_metadata)$)' | sort -u >"$work/api.txt"
[[ -s $work/api.txt ]] || { echo "no retro_* symbols in the Ymir adapter" >&2; exit 1; }
sed 's/.*/& ymir_&/' "$work/api.txt" >"$work/rename.txt"
for f in chd_open chd_close chd_read chd_get_header chd_get_metadata; do
    grep -qx "$f" "$work/api.txt" || { echo "Ymir's archive has no $f for the achievements' CHD reader" >&2; exit 1; }
done
"$objcopy" --keep-global-symbols="$work/api.txt" "$work/ymir.o" "$work/ymir-local.o"
"$objcopy" --redefine-syms="$work/rename.txt" "$work/ymir-local.o" "$work/ymir-ps5.o"
rm -f "$out/libymir.a"
"$ar" rcs "$out/libymir.a" "$work/ymir-ps5.o"
# The headers of the libchdr inside: the frontend compiles against these (Makefile, SwanStationPS5_CHDR_INCLUDE).
rm -rf "$out/include"
mkdir -p "$out/include"
cp -r "$ymir/vendor/libchdr/libchdr/include/libchdr" "$out/include/"
echo "==> [ymir] $(grep -c '^retro_' "$work/api.txt") libretro functions as ymir_retro_*, libchdr as ymir_chd_*"
echo "==> [ymir] $out/libymir.a"
