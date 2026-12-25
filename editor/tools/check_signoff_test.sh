#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Tests tools/check_signoff.sh on throw-away commits: which of them lack their author's sign-off.
set -u -o pipefail

# Usage: check_signoff_test.sh SCRIPT
# Builds one repository in a temporary folder, with no configuration of this machine's user or
# system, one commit per case, and runs SCRIPT on ranges of it. Every output is compared whole,
# with the exit code as its last line. Exits 77 (a skip for ctest) where git is not installed.

if [ "$#" -ne 1 ]; then
  printf 'usage: check_signoff_test.sh SCRIPT\n'
  exit 2
fi
script=$1
if ! command -v git >/dev/null 2>&1; then
  printf 'SKIP git not installed\n'
  exit 77
fi
root=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-signoff.XXXXXX") || exit 2
trap 'rm -rf "$root"' EXIT

export HOME="$root/home"
export GIT_CONFIG_NOSYSTEM=1
export GIT_CONFIG_GLOBAL=/dev/null
export GIT_CEILING_DIRECTORIES="$root"
export GIT_COMMITTER_NAME='Committer Example'
export GIT_COMMITTER_EMAIL='committer@example.org'
mkdir -p "$HOME" || exit 2
repo="$root/repo"
git -c init.defaultBranch=main init -q "$repo" || exit 2
tree=$(git -C "$repo" hash-object -t tree -w /dev/null) || exit 2

fail=0

# Passes when $2 (what happened) equals $3 (what should); $1 names the check.
expect() {
  if [ "$2" = "$3" ]; then
    printf 'ok   %s\n' "$1"
  else
    printf 'FAIL %s\n--- got\n%s\n--- wanted\n%s\n' "$1" "$2" "$3"
    fail=1
  fi
}

# Makes a commit of the empty tree by the author "$1 <$2>" with the parents listed in $3 (hashes
# separated by spaces) and the message on standard input, and prints its hash.
commit() {
  local parents=() parent
  for parent in $3; do
    parents+=(-p "$parent")
  done
  GIT_AUTHOR_NAME=$1 GIT_AUTHOR_EMAIL=$2 git -C "$repo" commit-tree "$tree" "${parents[@]}"
}

# Runs the script with the given arguments and prints its output, then "exit=" and its code.
run() {
  local out code
  out=$("$script" "$@" 2>&1)
  code=$?
  printf '%s\nexit=%s' "$out" "$code"
}

base=$(printf 'The first commit, before any rule\n' | commit 'Ann Example' ann@example.org '') ||
  exit 2

c1=$(printf 'Signed by its author\n\nSigned-off-by: Ann Example <ann@example.org>\n' |
  commit 'Ann Example' ann@example.org "$base") || exit 2
expect 'a commit signed off by its author' "$(run "$repo" "$base" "$c1")" \
  "$(printf 'checked 1, missing 0\nexit=0')"

c2=$(printf 'Not signed off\n' | commit 'Bob Example' bob@example.org "$c1") || exit 2
expect 'a commit with no sign-off' "$(run "$repo" "$c1" "$c2")" \
  "$(printf 'missing sign-off: %s by Bob Example <bob@example.org>\nchecked 1, missing 1\nexit=1' \
    "$c2")"

c3=$(printf 'Signed off by someone else\n\nSigned-off-by: Dan Other <dan@example.org>\n' |
  commit 'Cat Example' cat@example.org "$c2") || exit 2
expect 'a sign-off by someone else' "$(run "$repo" "$c2" "$c3")" \
  "$(printf 'missing sign-off: %s by Cat Example <cat@example.org>\nchecked 1, missing 1\nexit=1' \
    "$c3")"

two='Signed-off-by: Dan Other <dan@example.org>
Signed-off-by: Eve Example <eve@example.org>'
c4=$(printf 'Signed off by two\n\n%s\n' "$two" | commit 'Eve Example' eve@example.org "$c3") ||
  exit 2
expect 'the author among several sign-offs' "$(run "$repo" "$c3" "$c4")" \
  "$(printf 'checked 1, missing 0\nexit=0')"

c5=$(printf 'Signed off with another address\n\nSigned-off-by: Fay Example <fay@other.org>\n' |
  commit 'Fay Example' fay@example.org "$c4") || exit 2
expect 'the same name with another address' "$(run "$repo" "$c4" "$c5")" \
  "$(printf 'missing sign-off: %s by Fay Example <fay@example.org>\nchecked 1, missing 1\nexit=1' \
    "$c5")"

c6=$(printf 'Not a trailer\n\nSigned-off-by: Gus Example <gus@example.org>\n\nA last paragraph.\n' |
  commit 'Gus Example' gus@example.org "$c5") || exit 2
expect 'a sign-off that is not in the last paragraph' "$(run "$repo" "$c5" "$c6")" \
  "$(printf 'missing sign-off: %s by Gus Example <gus@example.org>\nchecked 1, missing 1\nexit=1' \
    "$c6")"

c7=$(printf 'More than the author\n\nSigned-off-by: Kim Example <kim@example.org> for Acme\n' |
  commit 'Kim Example' kim@example.org "$c6") || exit 2
expect 'a sign-off that only contains the author' "$(run "$repo" "$c6" "$c7")" \
  "$(printf 'missing sign-off: %s by Kim Example <kim@example.org>\nchecked 1, missing 1\nexit=1' \
    "$c7")"

c8=$(printf 'Signed with signs\n\nSigned-off-by: Ivy [Dev] Example <ivy+dev@example.org>\n' |
  commit 'Ivy [Dev] Example' ivy+dev@example.org "$c7") || exit 2
expect 'a name and an address with signs in them' "$(run "$repo" "$c7" "$c8")" \
  "$(printf 'checked 1, missing 0\nexit=0')"

c9=$(printf 'Reviewed, not signed off\n\nReviewed-by: Lea Example <lea@example.org>\n' |
  commit 'Lea Example' lea@example.org "$c8") || exit 2
expect 'a trailer of another kind' "$(run "$repo" "$c8" "$c9")" \
  "$(printf 'missing sign-off: %s by Lea Example <lea@example.org>\nchecked 1, missing 1\nexit=1' \
    "$c9")"

c10=$(printf 'Signed off in other letters\n\nSigned-off-by: max example <MAX@example.org>\n' |
  commit 'Max Example' max@example.org "$c9") || exit 2
expect 'a sign-off that differs in letter case' "$(run "$repo" "$c9" "$c10")" \
  "$(printf 'missing sign-off: %s by Max Example <max@example.org>\nchecked 1, missing 1\nexit=1' \
    "$c10")"

expect 'several commits, the oldest first' "$(run "$repo" "$c1" "$c10")" \
  "$(printf 'missing sign-off: %s by Bob Example <bob@example.org>
missing sign-off: %s by Cat Example <cat@example.org>
missing sign-off: %s by Fay Example <fay@example.org>
missing sign-off: %s by Gus Example <gus@example.org>
missing sign-off: %s by Kim Example <kim@example.org>
missing sign-off: %s by Lea Example <lea@example.org>
missing sign-off: %s by Max Example <max@example.org>
checked 9, missing 7
exit=1' "$c2" "$c3" "$c5" "$c6" "$c7" "$c9" "$c10")"

side=$(printf 'On a side branch\n\nSigned-off-by: Hal Example <hal@example.org>\n' |
  commit 'Hal Example' hal@example.org "$c10") || exit 2
merge=$(printf 'Merge the side branch, not signed off\n' |
  commit 'Hal Example' hal@example.org "$c10 $side") || exit 2
expect 'a merge commit is left out' "$(run "$repo" "$c10" "$merge")" \
  "$(printf 'checked 1, missing 0\nexit=0')"

expect 'the commits the anchor reaches are left out' "$(run "$repo" "$base" "$c6" "$c4")" \
  "$(printf 'missing sign-off: %s by Fay Example <fay@example.org>
missing sign-off: %s by Gus Example <gus@example.org>
checked 2, missing 2
exit=1' "$c5" "$c6")"

expect 'an anchor at the head leaves nothing' "$(run "$repo" "$base" "$c6" "$c6")" \
  "$(printf 'checked 0, missing 0\nexit=0')"

expect 'an empty range' "$(run "$repo" "$c2" "$c2")" "$(printf 'checked 0, missing 0\nexit=0')"
expect 'a base past the head' "$(run "$repo" "$c6" "$c2")" \
  "$(printf 'checked 0, missing 0\nexit=0')"

expect 'a revision that does not exist' "$(run "$repo" "$c1" nosuchbranch)" \
  "$(printf 'cannot list the commits of %s..nosuchbranch\nexit=2' "$c1")"

expect 'an anchor that does not exist' "$(run "$repo" "$c1" "$c2" nosuchanchor)" \
  "$(printf 'cannot list the commits of %s..%s\nexit=2' "$c1" "$c2")"

expect 'a folder that is not a repository' "$(run "$root/home" "$c1" "$c2")" \
  "$(printf 'cannot list the commits of %s..%s\nexit=2' "$c1" "$c2")"

usage='usage: check_signoff.sh REPO BASE HEAD [ANCHOR]'
expect 'too few arguments' "$(run "$repo" "$c1")" "$(printf '%s\nexit=2' "$usage")"
expect 'too many arguments' "$(run "$repo" "$c1" "$c2" "$c1" extra)" \
  "$(printf '%s\nexit=2' "$usage")"

exit "$fail"
