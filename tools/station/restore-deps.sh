#!/usr/bin/env bash
# Puts back the copy tools/station/backup-deps.sh kept of what the apps' build fetches from elsewhere, so a checkout
# builds even when those places are gone: the downloads in .deps/, the submodules, and the emulator cores in their
# folders. Only what is missing is put back; then build as usual (tools/station/build.sh).
#
#   tools/station/restore-deps.sh                          # from the "deps" release on GitHub
#   tools/station/restore-deps.sh cores                    # only some of it: downloads, submodules, cores
#   DEPS_DIR=~/station-deps tools/station/restore-deps.sh  # from a folder backup-deps.sh wrote (OUT=...)
#
# The build runs it by itself when a download, a clone or a submodule can't be fetched from where it lives (only the
# part it needs). The files it downloads from GitHub are kept in .deps/deps-copy/ for the next time.
#
# Settings: DEPS_REPO (default JJBurtenshaw/Station-deps), and the cores' folders as tools/station/build-one.sh has
# them (YMIR_SOURCE ~/Ymir, GEARGRAFX_SOURCE ~/Geargrafx, BLASTEM_SOURCE ~/BlastEm, BSNES_SOURCE ~/bsnes).
set -euo pipefail
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
cd "$root"
DEPS_REPO=${DEPS_REPO:-JJBurtenshaw/Station-deps}
DEPS_DIR=${DEPS_DIR:-}
YMIR_SOURCE=${YMIR_SOURCE:-$HOME/Ymir}
GEARGRAFX_SOURCE=${GEARGRAFX_SOURCE:-$HOME/Geargrafx}
BLASTEM_SOURCE=${BLASTEM_SOURCE:-$HOME/BlastEm}
BSNES_SOURCE=${BSNES_SOURCE:-$HOME/bsnes}
step() { printf '\n\033[1m==> %s\033[0m\n' "$*"; }
die() { printf '\n\033[31mERROR:\033[0m %s\n' "$*" >&2; exit 1; }

parts=("$@")
[[ ${#parts[@]} -gt 0 ]] || parts=(downloads submodules cores)
want() { [[ " ${parts[*]} " == *" $1 "* ]]; }
if [[ -n $DEPS_DIR ]]; then
    src=$(cd "$DEPS_DIR" && pwd)
else
    command -v gh >/dev/null && gh auth status >/dev/null 2>&1 || die "gh isn't signed in: gh auth login"
    src=$root/.deps/deps-copy
    mkdir -p "$src"
    step "The deps release ($DEPS_REPO): ${parts[*]}"
    patterns=()
    want downloads && patterns+=(-p deps-downloads.tar)
    want submodules && patterns+=(-p deps-submodules.tar.gz)
    want cores && patterns+=(-p 'deps-core-*')
    gh release download deps --repo "$DEPS_REPO" -D "$src" --skip-existing "${patterns[@]}" ||
        die "couldn't download the deps release from $DEPS_REPO"
fi
ls -la "$src"

if want downloads; then
step "Downloads (.deps) and cover lists"
[[ -f $src/deps-downloads.tar ]] || die "no deps-downloads.tar in $src"
tar -xf "$src/deps-downloads.tar" --skip-old-files
echo "in $root/.deps and $root/assets"
fi

if want submodules && [[ -f $src/deps-submodules.tar.gz ]]; then
step "Submodules"
    gitdir=$(git rev-parse --git-dir)
    tmp=$(mktemp -d)
    tar -xzf "$src/deps-submodules.tar.gz" -C "$tmp"
    mkdir -p "$gitdir/modules/third_party"
    for m in "$tmp"/.git/modules/third_party/*; do
        [[ -e $gitdir/modules/third_party/$(basename "$m") ]] || cp -r "$m" "$gitdir/modules/third_party/"
    done
    rm -rf "$tmp"
    # each submodule from the copy just put back: nothing fetched (a submodule's own folder is a pointer to it)
    git submodule init third_party/rcheevos third_party/swanstation >/dev/null
    for m in third_party/rcheevos third_party/swanstation; do
        [[ -e $m/.git ]] || { mkdir -p "$m" && echo "gitdir: $(realpath --relative-to="$m" "$gitdir/modules/$m")" >"$m/.git"; }
        git -C "$m" checkout --quiet --force "$(git ls-tree HEAD "$m" | awk '{print $3}')"
    done
    git submodule status third_party/rcheevos third_party/swanstation
fi

if want cores; then
step "Emulator cores"
for dest in "$YMIR_SOURCE" "$GEARGRAFX_SOURCE" "$BLASTEM_SOURCE" "$BSNES_SOURCE"; do
    name=$(basename "$dest")
    archive=$src/deps-core-${name,,}.tar.gz
    if [[ -d $dest/.git ]]; then
        echo "$name: already in $dest"
    elif [[ ! -f $archive ]]; then
        echo "$name: not in the copy"
    else
        tmp=$(mktemp -d)
        tar -xzf "$archive" -C "$tmp"
        mkdir -p "$(dirname "$dest")"
        mv "$tmp"/* "$dest"
        rm -rf "$tmp"
        echo "$name: in $dest, at $(git -C "$dest" log -1 --format='%h %s')"
    fi
done
fi

step "Done"
echo "Build as usual: tools/station/build.sh"
