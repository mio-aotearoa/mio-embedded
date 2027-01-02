#!/usr/bin/env bash
# Materialize third_party/ from the upstream sources pinned in flake.lock.
#
# All upstream revisions live in flake.lock as flake inputs. This script copies
# the locked source trees (nix build .#third-party) into third_party/ and turns
# each tree into a local git repository with one pristine commit, so the patch
# series in patches/ can be applied, inspected and refreshed with git apply.
#
# Usage:
#   scripts/sync-third-party.sh                 # sync from flake.lock (no-op if current)
#   scripts/sync-third-party.sh --force         # reset third_party even if current
#   scripts/sync-third-party.sh --from <dir>    # copy an already-built tree
#                                               # (nix run .#firmware uses this)
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TP="$ROOT/third_party"
STAMP="$TP/.flake-lock.sha256"
FORCE=0
SRC=""

while [ "$#" -gt 0 ]; do
    case "$1" in
        --force) FORCE=1; shift ;;
        --from)
            [ "$#" -ge 2 ] || { echo "error: --from needs a directory" >&2; exit 1; }
            SRC="$2"; shift 2 ;;
        *)
            echo "error: unknown argument: $1" >&2; exit 1 ;;
    esac
done

die() { echo "error: $*" >&2; exit 1; }

[ -f "$ROOT/flake.lock" ] || die "flake.lock not found in $ROOT"

EXPECTED=(
    wadamesh
    esp32-photoframe
    ESP32Drop
    FoA
    esp-wifi-hal
    esp32-ai
    esp32s3-arcade-3d
    voxel-flight
    neocalculator
    lvgl_pinyin_ime
    zstd
    TactileBrowser
    OpenOSC
    RuView
    sloop-fm1
    fm1-amb
    fm1-base
    choppah-sdk
    fm1-break-choppah
    m-bootloader
)

stamp="$(python3 - "$ROOT/flake.lock" <<'PY'
import hashlib, sys
print(hashlib.sha256(open(sys.argv[1], "rb").read()).hexdigest())
PY
)"

is_current() {
    [ -f "$STAMP" ] || return 1
    [ "$(cat "$STAMP")" = "$stamp" ] || return 1
    local d
    for d in "${EXPECTED[@]}"; do
        [ -d "$TP/$d" ] || return 1
    done
}

if [ "$FORCE" != 1 ] && is_current; then
    exit 0
fi

if [ -z "$SRC" ]; then
    command -v nix >/dev/null 2>&1 || die "nix is required to fetch the sources pinned in flake.lock"
    SRC="$(cd "$ROOT" && nix --extra-experimental-features 'nix-command flakes' \
        build --no-link --print-out-paths .#third-party)"
fi
[ -d "$SRC" ] || die "source tree not found: $SRC"

echo "==> syncing third_party from flake.lock"
mkdir -p "$TP"
for entry in "$SRC"/*; do
    name="$(basename "$entry")"
    dest="$TP/$name"
    rm -rf "$dest"
    cp -R "$entry" "$dest"
    chmod -R u+w "$dest"
    # A pristine local git repo lets patches.sh use git apply --reverse checks,
    # git diff for refresh, and git status for dirty trees.
    git init -q "$dest"
    git -C "$dest" add -A
    git -C "$dest" -c user.name=tdeck -c user.email=tdeck@localhost \
        commit -q --no-gpg-sign -m "flake.lock source: $name"
done
printf '%s\n' "$stamp" > "$STAMP"
echo "==> third_party ready"
