#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that editor/ is the Vermilion Editor of the last sync, but for the files named in a list.
set -u -o pipefail
export LC_ALL=C

# Usage: editor_differences.sh [--show] [REPO]        (REPO: this repository)
# Madder takes the editor from its own repository by merging its main (git merge -Xsubtree=editor),
# and changes it there, not here. The commit of the last sync is found in the history: of the
# editor's own commits (src/core/ stands at their top, not in editor/) that a merge brought in, the
# one that holds all the others. So a sync's pull request is merged with a merge commit, never
# squashed or rebased, which would lose that commit. Every file of editor/ as it is staged must be
# as it is there. A change that only Madder needs is allowed when tools/editor_differences.txt names
# its file: one path a line, below editor/; # begins a comment. A file named there that no longer
# differs is reported too, so the list stays true. --show prints the lines that differ.
# Exit: 0; 1 for a difference that is not named, or a name with no difference; 2 for a wrong usage,
# a git error, or syncs of which none holds the others; 77 (a skip for ctest) without git, or with a
# history that was cut short or holds no sync.

show=0
if [ "${1-}" = --show ]; then
  show=1
  shift
fi
if [ "$#" -gt 1 ] || [[ ${1-} == -* ]]; then
  printf 'usage: editor_differences.sh [--show] [REPO]\n' >&2
  exit 2
fi
repo=${1:-$(dirname "$0")/..}
if ! command -v git >/dev/null 2>&1; then
  printf 'SKIP git not installed\n'
  exit 77
fi
git() { command git --no-optional-locks -C "$repo" "$@"; }
if ! git rev-parse -q --verify HEAD >/dev/null 2>&1; then
  printf 'SKIP %s is no git repository\n' "$repo"
  exit 77
fi

has() { git rev-parse -q --verify "$1" >/dev/null 2>&1; }
syncs=()
while read -r merge parents; do
  has "$merge:editor" || continue # a merge of the editor's own history
  for parent in $parents; do
    if has "$parent:src/core" && ! has "$parent:editor"; then
      syncs+=("$parent")
    fi
  done
done < <(git log --merges --format='%H %P')
sync=
if [ "${#syncs[@]}" -gt 0 ]; then
  sync=$(git merge-base --independent "${syncs[@]}") || exit 2
  if [ "$(grep -c . <<<"$sync")" -gt 1 ]; then
    printf 'editor differences: none of these syncs holds the others:\n%s\n' "$sync"
    exit 2
  fi
fi
if [ -z "$sync" ]; then
  printf 'SKIP no sync of the editor in this history\n'
  exit 77
fi
printf 'last sync: %s\n' "$(git log -1 --format='%h %s' "$sync")"

list=$repo/tools/editor_differences.txt
named=
if [ -f "$list" ]; then
  named=$(sed 's/[[:space:]]*#.*//; /^[[:space:]]*$/d' "$list" | sort -u)
fi
if ! tree=$(git write-tree --prefix=editor/); then
  exit 2
fi
changed=$(git diff --name-only --no-renames "$sync" "$tree" | sort -u)
fail=0
while IFS= read -r path; do
  [ -n "$path" ] || continue
  if grep -qxF -- "$path" <<<"$named"; then
    printf 'named     editor/%s\n' "$path"
  else
    printf 'DIFFERENT editor/%s\n' "$path"
    fail=1
  fi
done <<<"$changed"
while IFS= read -r path; do
  [ -n "$path" ] || continue
  if ! grep -qxF -- "$path" <<<"$changed"; then
    printf 'THE SAME  editor/%s, but it is named in tools/editor_differences.txt\n' "$path"
    fail=1
  fi
done <<<"$named"
if [ "$show" -eq 1 ]; then
  git diff "$sync" "$tree"
fi
if [ "$fail" -ne 0 ]; then
  printf 'editor differences: change the editor in its own repository, or name the file\n'
  exit 1
fi
printf 'editor differences: %s\n' "$(grep -c . <<<"$changed") named, no other"
