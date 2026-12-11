#!/usr/bin/env bash
# Uploads one Station app to the PS5 over FTP, sending only the files that changed since the last upload.
# tools/station/upload.sh uploads them all.
#
#   SYSTEM=pce tools/station/upload-one.sh          the changed files
#   SYSTEM=pce tools/station/upload-one.sh --all    every file (after reinstalling, or if the console's copy is in doubt)
#   SYSTEM=pce tools/station/upload-one.sh --dry    list what would be sent, send nothing
#
# It remembers what it sent in ~/.<app>-uploaded (a checksum per file). A file is only marked as sent once its upload
# succeeds, so after a failure the next run picks up where it stopped. A file it sent before that the build no longer
# has (renamed or left out) is deleted from the console, and so is a folder left empty by that.
#
# Settings (environment variables, all optional):
#   SYSTEM    stub (default), saturn, pce, md or snes
#   PS5_HOST  the console's address  (default: 192.168.1.199)
#   PS5_PORT  its FTP port           (default: 2121)
#   PS5_USER  FTP user and password  (default: ps5 / ps5)
#   APP_DIR   the built app          (default: this checkout's dist/<title ID>, from src/profiles/<system>.h)
set -euo pipefail

PS5_HOST=${PS5_HOST:-192.168.1.199}
PS5_PORT=${PS5_PORT:-2121}
PS5_USER=${PS5_USER:-ps5}
PS5_PASS=${PS5_PASS:-ps5}
SYSTEM=${SYSTEM:-stub}
YS_DIR=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)
profile=$YS_DIR/src/profiles/$SYSTEM.h
[[ $SYSTEM =~ ^[a-z][a-z0-9]{1,15}$ && -f $profile ]] || { echo "no profile $profile: check SYSTEM" >&2; exit 1; }
title_id=$(sed -n 's/^#define SwanStationPS5_TITLE_ID "\(PPSA[0-9]*\)".*/\1/p' "$profile")
APP_DIR=${APP_DIR:-$YS_DIR/dist/$title_id}
# what was sent, kept where the kit's upload scripts kept it (so the first upload from here sends only what changed)
case $SYSTEM in
saturn) STATE=$HOME/.ymirstation-uploaded ;;
pce) STATE=$HOME/.turbostation-uploaded ;;
*) STATE=$HOME/.$SYSTEM-station-uploaded ;;
esac
REMOTE=/data/homebrew/$(basename "$APP_DIR")

all=false dry=false
for arg in "$@"; do
    case $arg in
    --all) all=true ;;
    --dry) dry=true ;;
    *) echo "usage: $0 [--all] [--dry]" >&2; exit 2 ;;
    esac
done

[[ -d $APP_DIR ]] || { echo "no app folder at $APP_DIR: build first (tools/station/build.sh $SYSTEM)" >&2; exit 1; }
touch "$STATE"
$all && ! $dry && : >"$STATE"

cd "$(dirname "$APP_DIR")"
app=$(basename "$APP_DIR")
sent=0 same=0 failed=0
while IFS= read -r -d '' file; do
    sum=$(sha256sum "$file" | cut -d' ' -f1)
    if ! $all && grep -qxF "$sum  $file" "$STATE"; then
        ((++same))
        continue
    fi
    if $dry; then
        echo "would send $file"
        ((++sent))
        continue
    fi
    echo "sending $file"
    if curl -sS --ftp-create-dirs -u "$PS5_USER:$PS5_PASS" -T "$file" "ftp://$PS5_HOST:$PS5_PORT${REMOTE%/*}/$file"; then
        # forget the file's old checksum, remember the new one
        awk -v f="$file" 'substr($0, 67) != f' "$STATE" >"$STATE.tmp"
        echo "$sum  $file" >>"$STATE.tmp"
        mv "$STATE.tmp" "$STATE"
        ((++sent))
    else
        echo "  failed: $file (it will be tried again next time)" >&2
        [[ $file == */eboot.bin ]] && echo "  (an eboot.bin in use can't be replaced: close the app on the PS5, then upload again)" >&2
        ((++failed))
    fi
done < <(find "$app" -type f -print0 | sort -z)

# files sent before that the build no longer has: deleted from the console, then their folders if the build has none
removed=0
declare -A gone_dirs=()
while IFS= read -r line; do
    file=${line:66}
    [[ -n $file && ! -e $file ]] || continue
    if $dry; then
        echo "would delete $file"
        ((++removed))
        continue
    fi
    echo "deleting $file"
    if curl -sS -o /dev/null -u "$PS5_USER:$PS5_PASS" -Q "DELE ${REMOTE%/*}/$file" "ftp://$PS5_HOST:$PS5_PORT/"; then
        ((++removed))
    else
        echo "  (could not delete it: it may already be gone)" >&2
    fi
    awk -v f="$file" 'substr($0, 67) != f' "$STATE" >"$STATE.tmp" && mv "$STATE.tmp" "$STATE"
    dir=${file%/*}
    while [[ $dir == */* && ! -d $dir ]]; do
        gone_dirs[$dir]=1
        dir=${dir%/*}
    done
done < <(cat "$STATE")
if ! $dry && ((${#gone_dirs[@]})); then
    # the deepest first
    while IFS= read -r dir; do
        curl -sS -o /dev/null -u "$PS5_USER:$PS5_PASS" -Q "RMD ${REMOTE%/*}/$dir" "ftp://$PS5_HOST:$PS5_PORT/" 2>/dev/null &&
            echo "deleted folder $dir"
    done < <(printf '%s\n' "${!gone_dirs[@]}" | awk '{ print length, $0 }' | sort -rn | cut -d' ' -f2-)
fi

if $dry; then
    echo "$sent to send, $same unchanged, $removed to delete"
else
    echo "$sent sent, $same unchanged, $removed deleted$( ((failed)) && echo ", $failed failed")"
fi
((failed == 0))
