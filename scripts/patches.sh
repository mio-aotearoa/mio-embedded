#!/usr/bin/env bash
# Apply / revert / inspect / rebase the local patch series that live on top of
# the upstream sources pinned in flake.lock.
#
# Upstream revisions are managed only in flake.lock. third_party/ is materialized
# from the locked flake inputs by scripts/sync-third-party.sh (called
# automatically when the lock file changed or the tree is missing).
#
# Usage:
#   scripts/patches.sh sync                      # materialize third_party from flake.lock
#   scripts/patches.sh apply [project...]
#   scripts/patches.sh revert [project...]
#   scripts/patches.sh status [project...]
#   scripts/patches.sh refresh <project>        # capture worktree diff as one patch
#   scripts/patches.sh rebase <project>         # resync flake.lock rev, re-apply series
#
# A "project" is a directory name under patches/; its tree defaults to
# third_party/<project>. When the patched code is a nested tree (the browser
# engine sits inside third_party/TactileBrowser), patches/<project>/dir names
# that path instead. With no project argument every project is processed.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
PATCH_ROOT="$ROOT/patches"
TP_ROOT="$ROOT/third_party"

die() { echo "error: $*" >&2; exit 1; }
info() { echo "==> $*"; }

projects() {
    if [ "$#" -gt 0 ]; then
        printf '%s\n' "$@"
    else
        # Portable across GNU and BSD find (no -printf).
        find "$PATCH_ROOT" -mindepth 1 -maxdepth 1 -type d | sed 's|.*/||' | sort
    fi
}

series_file() { echo "$PATCH_ROOT/$1/series"; }
subdir_file() { echo "$PATCH_ROOT/$1/dir"; }

project_dir() {
    local rel="$1"
    if [ -f "$(subdir_file "$1")" ]; then
        rel="$(cat "$(subdir_file "$1")")"
    fi
    echo "$TP_ROOT/$rel"
}

project_input() {
    case "$1" in
        ESP32Drop) echo "esp32-drop" ;;
        FoA) echo "foa" ;;
        TactileBrowser | TactileBrowserCore) echo "tactile-browser" ;;
        lvgl_pinyin_ime) echo "lvgl-pinyin-ime" ;;
        neocalculator) echo "neocalculator" ;;
        RuView) echo "ruview" ;;
        sloop-fm1-amb) echo "sloop-fm1" ;;
        *) echo "$1" ;;
    esac
}

lock_rev() {
    python3 - "$ROOT/flake.lock" "$(project_input "$1")" <<'PY'
import json, sys
d = json.load(open(sys.argv[1]))
node = d.get("nodes", {}).get(sys.argv[2], {})
print(node.get("locked", {}).get("rev", "unknown")[:12])
PY
}

sync_sources() {
    "$ROOT/scripts/sync-third-party.sh" "$@"
}

# Project trees can be nested inside another patched repo (TactileBrowser's
# lexbor). Run git from the repository root and add the nested path with
# --directory so git apply touches the right tree.
git_top() { git -C "$1" rev-parse --show-toplevel; }

git_rel() {
    local dir="$1" top rel
    top="$(git_top "$dir")"
    rel="${dir#"$top"}"
    echo "${rel#/}"
}

git_apply_in() {
    local dir="$1"; shift
    local top rel
    top="$(git_top "$dir")"
    rel="$(git_rel "$dir")"
    if [ -n "$rel" ]; then
        git -C "$top" apply --directory="$rel" "$@"
    else
        git -C "$top" apply "$@"
    fi
}

git_status_in() {
    local dir="$1" top rel
    top="$(git_top "$dir")"
    rel="$(git_rel "$dir")"
    if [ -n "$rel" ]; then
        git -C "$top" status --porcelain -- "$rel"
    else
        git -C "$top" status --porcelain
    fi
}

git_diff_in() {
    local dir="$1" top rel
    top="$(git_top "$dir")"
    rel="$(git_rel "$dir")"
    if [ -n "$rel" ]; then
        git -C "$top" diff -- "$rel"
    else
        git -C "$top" diff
    fi
}

check_project() {
    local p="$1" dir
    dir="$(project_dir "$p")"
    [ -d "$dir" ] || die "no source tree at ${dir#$ROOT/} (run: scripts/patches.sh sync)"
    [ -f "$(series_file "$p")" ] || die "no series file at patches/$p/series"
}

last_patch() {
    local patch last=""
    while IFS= read -r patch; do
        [ -n "$patch" ] || continue
        case "$patch" in \#*) continue ;; esac
        last="$patch"
    done < "$(series_file "$1")"
    echo "$last"
}

# True when $2's tree already carries the whole series. Only the LAST patch is a
# safe probe: a later patch in a series can add lines inside the hunks of an
# earlier one, so an earlier patch no longer reverse-applies on a patched tree.
series_applied() {
    local dir="$1" last
    last="$(last_patch "$2")"
    [ -n "$last" ] && git_apply_in "$dir" --check --reverse "$PATCH_ROOT/$2/$last" >/dev/null 2>&1
}

# Apply one patch, tolerating an already-applied patch.
apply_patch() {
    local dir="$1" patch="$2"
    if git_apply_in "$dir" --check --reverse "$patch" >/dev/null 2>&1; then
        echo "    already applied: $(basename "$patch")"
        return 0
    fi
    if ! git_apply_in "$dir" "$patch"; then
        die "failed to apply $(basename "$patch") in $dir (resolve manually, then 'patches.sh refresh')"
    fi
    echo "    applied: $(basename "$patch")"
}

revert_patch() {
    local dir="$1" patch="$2"
    if git_apply_in "$dir" --check --reverse "$patch" >/dev/null 2>&1; then
        git_apply_in "$dir" --reverse "$patch"
        echo "    reverted: $(basename "$patch")"
    else
        echo "    not applied: $(basename "$patch")"
    fi
}

do_apply() {
    local p="$1" dir patch patches=() i next=0
    sync_sources
    check_project "$p"
    dir="$(project_dir "$p")"
    while IFS= read -r patch; do
        [ -n "$patch" ] || continue
        case "$patch" in \#*) continue ;; esac
        [ -f "$PATCH_ROOT/$p/$patch" ] || die "patches/$p/$patch listed in series but missing"
        patches+=("$patch")
    done < "$(series_file "$p")"
    # Later patches can change the context of earlier ones. Start after the
    # newest applied patch, whose own context is still intact.
    for ((i=${#patches[@]}-1; i>=0; i--)); do
        if git_apply_in "$dir" --check --reverse "$PATCH_ROOT/$p/${patches[i]}" >/dev/null 2>&1; then
            next=$((i + 1))
            break
        fi
    done
    if [ "$next" -eq "${#patches[@]}" ]; then
        info "patches/$p already applied"
        return 0
    fi
    info "applying patches/$p"
    for ((i=next; i<${#patches[@]}; i++)); do
        apply_patch "$dir" "$PATCH_ROOT/$p/${patches[i]}"
    done
}

do_revert() {
    local p="$1" dir patch patches=()
    sync_sources
    check_project "$p"
    dir="$(project_dir "$p")"
    info "reverting patches/$p"
    while IFS= read -r patch; do
        [ -n "$patch" ] || continue
        case "$patch" in \#*) continue ;; esac
        patches+=("$patch")
    done < "$(series_file "$p")"
    for (( i=${#patches[@]}-1; i>=0; i-- )); do
        revert_patch "$dir" "$PATCH_ROOT/$p/${patches[$i]}"
    done
}

do_status() {
    local p="$1" dir patch
    sync_sources
    check_project "$p"
    dir="$(project_dir "$p")"
    echo "-- $p ($(project_input "$p") @ $(lock_rev "$p"))"
    local whole=0
    series_applied "$dir" "$p" && whole=1
    while IFS= read -r patch; do
        [ -n "$patch" ] || continue
        case "$patch" in \#*) continue ;; esac
        if [ "$whole" = 1 ] || git_apply_in "$dir" --check --reverse "$PATCH_ROOT/$p/$patch" >/dev/null 2>&1; then
            echo "   applied     $patch"
        elif git_apply_in "$dir" --check "$PATCH_ROOT/$p/$patch" >/dev/null 2>&1; then
            echo "   not applied $patch"
        else
            echo "   conflicts   $patch"
        fi
    done < "$(series_file "$p")"
    if [ -n "$(git_status_in "$dir")" ]; then
        echo "   note: worktree is dirty (patched series or local edits)"
    fi
}

do_refresh() {
    local p="$1" dir out
    [ "$#" -eq 1 ] || die "usage: patches.sh refresh <project>"
    sync_sources
    check_project "$p"
    dir="$(project_dir "$p")"
    out="$PATCH_ROOT/$p/9999-worktree.patch"
    if [ -z "$(git_status_in "$dir")" ]; then
        die "third_party/$p has no changes to capture"
    fi
    git_diff_in "$dir" > "$out"
    info "captured worktree diff to ${out#$ROOT/}"
    echo "    review it, then replace the relevant numbered patch (or add it to the series)."
}

do_rebase() {
    local p="$1" q dir applied=()
    [ -n "$p" ] || die "usage: patches.sh rebase <project>"
    [ -f "$(series_file "$p")" ] || die "no series file at patches/$p/series"
    # Remember which series were applied before the source reset.
    for q in $(projects); do
        dir="$(project_dir "$q")"
        [ -d "$dir" ] || continue
        if series_applied "$dir" "$q"; then
            applied+=("$q")
        fi
    done
    info "resetting third_party to the flake.lock revision"
    sync_sources --force
    check_project "$p"
    local seen=0
    for q in "${applied[@]}"; do
        [ "$q" = "$p" ] && seen=1
    done
    if [ "$seen" = 0 ]; then
        applied+=("$p")
    fi
    for q in "${applied[@]}"; do
        do_apply "$q"
    done
    echo
    echo "Rebase done on the flake.lock revision for $(project_input "$p") ($(lock_rev "$p"))."
    echo "To bump upstream: nix flake update $(project_input "$p") && scripts/patches.sh rebase $p"
    echo "If a hunk conflicted, resolve it in third_party/, then:"
    echo "    scripts/patches.sh refresh $p   # capture the resolved worktree"
    echo "    # move the captured change into the numbered patch and re-apply cleanly"
}

cmd="${1:-}"; shift || true
case "$cmd" in
    sync)    sync_sources "$@" ;;
    apply)   for p in $(projects "$@"); do do_apply "$p"; done ;;
    revert)  for p in $(projects "$@"); do do_revert "$p"; done ;;
    status)  for p in $(projects "$@"); do do_status "$p"; done ;;
    refresh) do_refresh "$@" ;;
    rebase)  do_rebase "$@" ;;
    *) sed -n '2,19p' "$0" | sed 's/^# \{0,1\}//'; exit 1 ;;
esac
