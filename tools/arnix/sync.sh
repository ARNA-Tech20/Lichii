#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Arnix: merges Lichii's branch into the current one without fighting over the name.
#
#   tools/arnix/sync.sh [UPSTREAM_COMMIT]      default: FETCH_HEAD
#
# Lichii's tree is first committed with Arnix's name and colours (rebrand.py), on top of the same
# commit for the previous sync. Merging that commit leaves only real conflicts: places where
# Arnix and Lichii changed the same code. Exits 1 with the merge left open when there are any.
set -euo pipefail

root=$(git rev-parse --show-toplevel)
upstream=$(git rev-parse --verify "${1:-FETCH_HEAD}^{commit}")
tool=$(mktemp)
tree=$(mktemp -d)
trap 'git -C "$root" worktree remove --force "$tree" 2>/dev/null || true; rm -f "$tool"' EXIT
cp "$root/tools/arnix/rebrand.py" "$tool"

# branded COMMIT PARENT...: a commit with COMMIT's tree, renamed
branded() {
    local commit=$1
    shift
    git -C "$root" worktree add -q --detach "$tree" "$commit" >&2
    python3 "$tool" "$tree" > /dev/null
    git -C "$tree" add -A
    local id
    id=$(git -C "$tree" commit-tree "$(git -C "$tree" write-tree)" "${@/#/-p}" \
        -m "Lichii ${commit::8} with Arnix's name and colours

Arnix-Branded: $commit")
    git -C "$root" worktree remove --force "$tree" >&2
    echo "$id"
}

if git merge-base --is-ancestor "$upstream" HEAD; then
    echo "Already has Lichii ${upstream::8}"
    exit 0
fi

previous=$(git log -1 --format=%H --grep='^Arnix-Branded: ' HEAD)
if [[ -z "$previous" ]]; then
    # First time: brand the point both sides share and record it as merged.
    base=$(git merge-base HEAD "$upstream")
    previous=$(branded "$base" "$base")
    git merge -q -s ours --no-edit -m "Start of the branded Lichii history (${base::8})" "$previous"
fi
next=$(branded "$upstream" "$previous" "$upstream")
count=$(git rev-list --count --no-merges "HEAD..$upstream")
echo "Merging Lichii ${upstream::8}: $count new commits"
git merge --no-ff --no-edit -m "Merge Lichii ${upstream::8} ($count commits)" "$next"
