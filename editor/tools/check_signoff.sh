#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that every commit of a range, merges aside, carries a sign-off by its own author.
set -u -o pipefail

# Usage: check_signoff.sh REPO BASE HEAD [ANCHOR]
# Lists the non-merge commits of BASE..HEAD, oldest first, dropping those ANCHOR reaches when it
# is given, and reports each that has no Signed-off-by trailer equal to its own author.
# Exit codes: 0 every commit is signed off, 1 at least one is not, 2 a bad argument or a git
# error, 77 git is not installed (a skip for ctest).

if [ "$#" -ne 3 ] && [ "$#" -ne 4 ]; then
  printf 'usage: check_signoff.sh REPO BASE HEAD [ANCHOR]\n'
  exit 2
fi
repo=$1
base=$2
head=$3
anchor=${4-}

if ! command -v git >/dev/null 2>&1; then
  printf 'SKIP git not installed\n'
  exit 77
fi

range=("$base..$head")
if [ -n "$anchor" ]; then
  range+=("^$anchor")
fi

if ! commits=$(git -C "$repo" rev-list --no-merges --reverse "${range[@]}" 2>/dev/null); then
  printf 'cannot list the commits of %s..%s\n' "$base" "$head"
  exit 2
fi

checked=0
missing=0
while IFS= read -r commit; do
  [ -n "$commit" ] || continue
  checked=$((checked + 1))
  author=$(git -C "$repo" log -1 --format='%an <%ae>' "$commit")
  signoffs=$(git -C "$repo" log -1 --format='%(trailers:key=Signed-off-by,valueonly)' "$commit")
  if ! printf '%s\n' "$signoffs" | grep -qxF -- "$author"; then
    printf 'missing sign-off: %s by %s\n' "$commit" "$author"
    missing=$((missing + 1))
  fi
done <<<"$commits"

printf 'checked %d, missing %d\n' "$checked" "$missing"
if [ "$missing" -gt 0 ]; then
  exit 1
fi
exit 0
