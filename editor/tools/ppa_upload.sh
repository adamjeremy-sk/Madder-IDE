#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Builds the signed source packages of the committed tree for each Ubuntu release and uploads them to the PPA.
set -u -o pipefail

# Usage: tools/ppa_upload.sh [--dry-run]
# 1. The upstream tarball of HEAD (tools/source_tarball.sh), its version taken from the newest entry
#    of HEAD's debian/changelog.
# 2. For noble, resolute and stonking: that tarball unpacked with HEAD's debian/, the changelog set
#    for the release (tools/debian_series.sh), then `dpkg-buildpackage -S -sa -d` signed with
#    Adam's key; the three source packages must carry the same tarball.
# 3. `dput` of the three _source.changes to ppa:adamjeremy-sk/vermilion.
# A real upload refuses a tree with changes that are not committed. --dry-run does 1 and 2 unsigned
# and uploads nothing, so it needs no key and no network; it takes the work tree as it would be
# committed instead of HEAD (a tree written through a temporary index: the real index is not
# touched). Exits 77 (a skip for ctest) outside a git work tree or without dpkg-buildpackage or dh.

key=BD192105D1EA9F985672CA36270B03703093AFC7
ppa=ppa:adamjeremy-sk/vermilion
releases='noble resolute stonking'

dry=0
case "$#:${1-}" in
0:) ;;
1:--dry-run) dry=1 ;;
*)
  printf 'usage: ppa_upload.sh [--dry-run]\n'
  exit 2
  ;;
esac

skip() {
  printf 'SKIP %s\n' "$1"
  exit 77
}
command -v git >/dev/null 2>&1 || skip 'git is not installed'
root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel 2>/dev/null) || skip 'not in a git work tree'
command -v dpkg-buildpackage >/dev/null 2>&1 || skip 'dpkg-buildpackage is not installed (dpkg-dev)'
command -v dh >/dev/null 2>&1 || skip 'dh is not installed (debhelper)'
if [ "$dry" -eq 0 ]; then
  for tool in dput gpg; do
    if ! command -v "$tool" >/dev/null 2>&1; then
      printf 'MISSING %s: sudo apt install devscripts debhelper dput\n' "$tool"
      exit 1
    fi
  done
  if [ -n "$(git -C "$root" status --porcelain)" ]; then
    printf 'UNCOMMITTED changes: commit them first; the upload is made from HEAD\n'
    exit 1
  fi
fi

work=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-ppa.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT
if [ "$dry" -eq 1 ]; then
  source=$(GIT_INDEX_FILE="$work/index" git -C "$root" add -A &&
    GIT_INDEX_FILE="$work/index" git -C "$root" write-tree) || exit 1
  printf 'the work tree as it would be committed (tree %s)\n' "${source:0:7}"
else
  source=HEAD
  printf 'HEAD %s\n' "$(git -C "$root" rev-parse --short HEAD)"
fi
first=$(git -C "$root" show "$source:debian/changelog" | head -n 1)
full=$(printf '%s\n' "$first" | sed -n 's/^vermilion (\([^)]*\)) .*/\1/p')
if [ -z "$full" ]; then
  printf 'BAD-FIRST-LINE %s\n' "$first"
  exit 1
fi
upstream=${full%-*}
orig="vermilion_$upstream.orig.tar.gz"
printf 'version %s\n' "$full"
"$root/tools/source_tarball.sh" "$source" "$upstream" "$work/$orig" || exit 1

if [ "$dry" -eq 1 ]; then
  sign=(-us -uc)
else
  sign=(--sign-key="$key")
fi
changes=()
for release in $releases; do
  dir="$work/$release"
  mkdir -p "$dir" && cp "$work/$orig" "$dir/" && tar -xzf "$dir/$orig" -C "$dir" || exit 1
  git -C "$root" archive --format=tar "$source" debian | tar -x -C "$dir/vermilion-$upstream" || exit 1
  "$root/tools/debian_series.sh" "$dir/vermilion-$upstream" "$release" || exit 1
  if ! (cd "$dir/vermilion-$upstream" && dpkg-buildpackage -S -sa -d "${sign[@]}") \
    >"$work/$release.log" 2>&1; then
    cat "$work/$release.log"
    printf 'SOURCE-PACKAGE-FAILED %s\n' "$release"
    exit 1
  fi
  found=("$dir"/*_source.changes)
  changes+=("${found[0]}")
  printf 'source package %s\n' "$(basename "${found[0]}")"
done

# Each .dsc lists the tarball's sha256 once; all must name the same tarball.
sums=$(for dsc in "$work"/*/*.dsc; do
  sed -n '/^Checksums-Sha256:/,/^[^ ]/p' "$dsc" | awk -v name="$orig" '$3 == name { print $1 }'
done)
if [ "$(printf '%s\n' "$sums" | grep -c .)" -ne "${#changes[@]}" ] ||
  [ "$(printf '%s\n' "$sums" | sort -u | grep -c .)" -ne 1 ]; then
  printf 'TARBALLS-DIFFER between the source packages\n'
  exit 1
fi

if [ "$dry" -eq 1 ]; then
  printf 'dry run: %d source packages, unsigned; nothing uploaded\n' "${#changes[@]}"
  exit 0
fi
for file in "${changes[@]}"; do
  dput "$ppa" "$file" || exit 1
done
printf 'uploaded %d source packages to %s\n' "${#changes[@]}" "$ppa"
