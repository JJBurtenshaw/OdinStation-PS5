#!/usr/bin/env bash
# Backs up the whole Station project into one file, STATION-backup-<date>_<time>.tar.gz: what can't be fetched again.
#
#   tools/station/backup.sh                                        # into your home folder
#   BACKUP_DIR=/mnt/c/Users/jon/Documents tools/station/backup.sh  # into another folder (here, Windows' Documents)
#
# In it:
#   - this checkout, ~/StubStation, with its .git: every branch (station, and the apps' ymirstation, turbostation,
#     megastation, cyclestation) with all their history, uncommitted changes and untracked files, .env and notes too
#   - the upload scripts' records of what is on the PS5 (~/.ymirstation-uploaded and the others), so the first upload
#     after a restore sends only what changed
# Left out, as the build makes or fetches them again: build/ and dist/ (the build's output) and .deps/ (what it
# downloads; tools/station/backup-deps.sh keeps a copy of those in the private Station-deps repository). The emulators'
# sources (~/Ymir, ~/Geargrafx, ~/BlastEm, ~/bsnes) are cloned again by the build at the commits it was tested on, and
# the apps' folders (~/YmirStation-repo and the others) are made again by the release scripts.
#
# To restore, on this computer or another:
#   tar -xzf STATION-backup-<date>_<time>.tar.gz -C ~
#   cd ~/StubStation && git worktree prune && tools/station/build.sh
set -euo pipefail

YS_DIR=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
BACKUP_DIR=${BACKUP_DIR:-$HOME}
[[ -d $BACKUP_DIR ]] || { echo "no folder $BACKUP_DIR" >&2; exit 1; }
out=$(realpath "$BACKUP_DIR")/STATION-backup-$(date +%F_%H%M).tar.gz
parent=$(dirname "$YS_DIR") name=$(basename "$YS_DIR")
[[ $parent == "$HOME" ]] || echo "note: the checkout is $YS_DIR, not in your home folder: restore it with -C $parent"

# the upload records, those there are
states=()
for f in "$HOME"/.ymirstation-uploaded "$HOME"/.turbostation-uploaded "$HOME"/.*-station-uploaded; do
    [[ -f $f ]] && states+=("$(basename "$f")")
done

echo "==> Backing up $YS_DIR"
echo "branch $(git -C "$YS_DIR" branch --show-current) at $(git -C "$YS_DIR" log -1 --format='%h %s')"
changed=$(git -C "$YS_DIR" status --porcelain --ignore-submodules | wc -l)
((changed == 0)) || echo "with $changed uncommitted or untracked files (they are in the backup too)"
echo "branches: $(git -C "$YS_DIR" for-each-ref --format='%(refname:short)' refs/heads | tr '\n' ' ')"

tar -czf "$out.part" \
    -C "$parent" --exclude="$name/build" --exclude="$name/dist" --exclude="$name/.deps" "$name" \
    ${states[@]:+-C "$HOME" "${states[@]}"}
gzip -t "$out.part" # a complete, readable archive before it takes the final name
mv "$out.part" "$out"

echo "==> Done"
echo "$out ($(du -h "$out" | cut -f1), $(tar -tzf "$out" | wc -l) files)"
