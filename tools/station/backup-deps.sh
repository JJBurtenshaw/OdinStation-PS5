#!/usr/bin/env bash
# Keeps a copy of everything the apps' build fetches from elsewhere, so the apps can still be built if any of those
# places disappears: the RADV Vulkan driver build (from SwanStationPS5's releases), the PS5 payload SDK, PacBrew's
# libraries, zlib, the cover lists made from libretro-thumbnails, the submodules (SwanStation's libretro core, rcheevos) and the four emulator cores at the commits the
# apps are tested on. The copy is the "deps" release of a private repository of its own (DEPS_REPO, made the first time);
# anyone else's build fetches them from where they live. tools/station/restore-deps.sh puts it back.
#
#   tools/station/build.sh && tools/station/backup-deps.sh      # once every app has been built (all downloads here)
#   OUT=~/station-deps tools/station/backup-deps.sh             # the files in a folder only, nothing uploaded
#
# Settings: DEPS_REPO (default JJBurtenshaw/Station-deps), and the cores' folders as tools/station/build-one.sh has
# them (YMIR_SOURCE ~/Ymir, GEARGRAFX_SOURCE ~/Geargrafx, BLASTEM_SOURCE ~/BlastEm, BSNES_SOURCE ~/bsnes).
# Run it again after a core or a dependency changes version: the release's files are replaced.
set -euo pipefail
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
cd "$root"
DEPS_REPO=${DEPS_REPO:-JJBurtenshaw/Station-deps}
OUT=${OUT:-}
YMIR_SOURCE=${YMIR_SOURCE:-$HOME/Ymir}
GEARGRAFX_SOURCE=${GEARGRAFX_SOURCE:-$HOME/Geargrafx}
BLASTEM_SOURCE=${BLASTEM_SOURCE:-$HOME/BlastEm}
BSNES_SOURCE=${BSNES_SOURCE:-$HOME/bsnes}
step() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }
die() { printf '\n\033[31mERROR:\033[0m %s\n' "$*" >&2; exit 1; }

if [[ -n $OUT ]]; then
    mkdir -p "$OUT"
    work=$(cd "$OUT" && pwd)
else
    command -v gh >/dev/null && gh auth status >/dev/null 2>&1 || die "gh isn't signed in: gh auth login"
    work=$(mktemp -d)
    trap 'rm -rf "$work"' EXIT
fi

step "The RADV driver build"
radv_tag=$(sed -n 's/^tag=\${RADV_RELEASE_TAG:-\(.*\)}$/\1/p' tools/fetch-radv.sh)
[[ -n $radv_tag ]] || die "no RADV release tag in tools/fetch-radv.sh"
radv_dir=.deps/native/radv-download/$radv_tag
# tools/fetch-radv.sh keeps its download there; installed before it did, it downloads it again
[[ -f $radv_dir/radv-release.tar.zst && -f $radv_dir/ps5-payload-sdk.tar.zst ]] || rm -f .deps/native/radv-release/.tag
bash tools/fetch-radv.sh
[[ -f $radv_dir/radv-release.tar.zst && -f $radv_dir/ps5-payload-sdk.tar.zst ]] || die "no $radv_dir/*.tar.zst"
echo "$radv_tag"

step "Downloaded archives (.deps) and cover lists"
files=()
while IFS= read -r f; do files+=("$f"); done < <(find .deps -maxdepth 4 -type f -not -path ".deps/deps-copy/*" \
    \( -name '*.zip' -o -name '*.tar.gz' -o -name '*.tar.xz' -o -name '*.tar.zst' -o -name '*.tgz' \) | sort)
[[ -d .deps/lapy ]] && files+=(.deps/lapy) # the Lapy helper's sources, when it was built
# the cover lists each app's build made from libretro-thumbnails (assets/<system>-*-index.txt: not in the repository)
while IFS= read -r f; do files+=("$f"); done < <({ git ls-files -o --exclude-standard assets; git ls-files -o -i --exclude-standard assets; } |
    grep -- '-index\.txt$' | sort -u)
((${#files[@]} > 0)) || die "nothing in .deps: build first (tools/station/build.sh)"
printf '  %s\n' "${files[@]}"
tar -cf "$work/deps-downloads.tar" "${files[@]}" # (already compressed)

step "Submodules (.git/modules)"
git submodule update --init third_party/rcheevos third_party/swanstation >/dev/null
tar -czf "$work/deps-submodules.tar.gz" .git/modules
git submodule status

step "Emulator cores"
for src in "$YMIR_SOURCE" "$GEARGRAFX_SOURCE" "$BLASTEM_SOURCE" "$BSNES_SOURCE"; do
    name=$(basename "$src")
    if [[ ! -d $src/.git ]]; then
        echo "warning: no $src (its app not built here?): not kept"
        continue
    fi
    echo "$name at $(git -C "$src" log -1 --format='%h %s')"
    tar -czf "$work/deps-core-${name,,}.tar.gz" -C "$(dirname "$src")" "$name"
done
ls -la "$work"

if [[ -n $OUT ]]; then
    step "Done"
    echo "In $work (tools/station/restore-deps.sh with DEPS_DIR=$work puts them back)"
    exit 0
fi

step "GitHub release deps ($DEPS_REPO)"
# the private repository the copy lives in, made the first time (with a README, so it can hold a release)
if ! gh repo view "$DEPS_REPO" >/dev/null 2>&1; then
    gh repo create "$DEPS_REPO" --private --add-readme \
        --description "Private: a copy of the Station apps' build dependencies and archived history" >/dev/null
    echo "created $DEPS_REPO (private)"
fi
if ! gh release view deps --repo "$DEPS_REPO" >/dev/null 2>&1; then
    gh release create deps --repo "$DEPS_REPO" --title "Build dependencies" \
        --notes "A copy of what the apps' build fetches from elsewhere, for tools/station/restore-deps.sh. Not an app release."
fi
# the RADV files keep their own names: tools/fetch-radv.sh downloads them from here when SwanStationPS5's are gone
cp "$radv_dir/radv-release.tar.zst" "$radv_dir/ps5-payload-sdk.tar.zst" "$work/"
echo "$radv_tag" >"$work/radv-tag.txt"
gh release upload deps --repo "$DEPS_REPO" --clobber "$work"/*
step "Done"
echo "https://github.com/$DEPS_REPO/releases/tag/deps"
