#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that CHANGELOG.md has a section for every version, the program's version first.
set -u -o pipefail

# Usage: check_changelog_md.sh CHANGELOG_MD DEBIAN_CHANGELOG APPSTREAM VERSION
# CHANGELOG.md has one section per version, headed "## VERSION (YYYY-MM-DD)", newest first. Checks:
# every "## " heading has that form, no version has two sections and no section is dated after the
# one above it; the first section is VERSION; every version of DEBIAN_CHANGELOG (the part before
# the last "-") has a section; every release of the APPSTREAM file has a section with the release's
# date. A tree unpacked from a release's source tarball has no debian/: the versions of
# DEBIAN_CHANGELOG are then not checked.

if [ "$#" -ne 4 ]; then
  printf 'usage: check_changelog_md.sh CHANGELOG_MD DEBIAN_CHANGELOG APPSTREAM VERSION\n'
  exit 2
fi
notes=$1
debian=$2
appstream=$3
version=$4

if [ ! -f "$notes" ]; then
  printf 'MISSING %s\n' "$notes"
  exit 1
fi

fail=0
# "VERSION DATE", one line for each section, in the file's order.
sections=''
previous=''
while IFS= read -r line; do
  entry=$(printf '%s\n' "$line" |
    sed -n 's/^## \([^ ()]*\) (\([0-9]\{4\}-[0-9][0-9]-[0-9][0-9]\))$/\1 \2/p')
  if [ -z "$entry" ]; then
    printf 'BAD-HEADING %s\n' "$line"
    fail=1
    continue
  fi
  when=${entry#* }
  if [ -n "$previous" ] && [[ "$when" > "$previous" ]]; then
    printf 'ORDER %s is dated after the section above it (%s)\n' "$entry" "$previous"
    fail=1
  fi
  previous=$when
  sections+="$entry"$'\n'
done < <(grep '^## ' "$notes")

# The date of a version's section, or nothing.
date_of() {
  printf '%s' "$sections" | awk -v v="$1" '$1 == v { print $2; exit }'
}

for twice in $(printf '%s' "$sections" | cut -d ' ' -f 1 | sort | uniq -d); do
  printf 'TWO-SECTIONS %s\n' "$twice"
  fail=1
done

newest=$(printf '%s' "$sections" | head -n 1 | cut -d ' ' -f 1)
if [ "$newest" = "$version" ]; then
  printf 'newest section %s\n' "$newest"
else
  printf 'NEWEST-SECTION %s, but the version is %s\n' "${newest:-missing}" "$version"
  fail=1
fi

if [ -f "$debian" ]; then
  while IFS= read -r full; do
    upstream=${full%-*}
    if [ -n "$(date_of "$upstream")" ]; then
      printf 'debian/changelog %s: section %s\n' "$full" "$upstream"
    else
      printf 'NO-SECTION for debian/changelog %s\n' "$full"
      fail=1
    fi
  done < <(sed -n 's/^vermilion (\([^)]*\)) .*/\1/p' "$debian")
else
  printf 'no %s: its versions are not checked\n' "$debian"
fi

releases=0
while IFS= read -r tag; do
  release=$(printf '%s\n' "$tag" | sed -n 's/.* version="\([^"]*\)".*/\1/p')
  when=$(printf '%s\n' "$tag" | sed -n 's/.* date="\([^"]*\)".*/\1/p')
  releases=$((releases + 1))
  section=$(date_of "$release")
  if [ -z "$section" ]; then
    printf 'NO-SECTION for the AppStream release %s\n' "${release:-without a version}"
    fail=1
  elif [ "$section" != "$when" ]; then
    printf 'DATE the AppStream release %s is dated %s, its section %s\n' "$release" \
      "${when:-nothing}" "$section"
    fail=1
  else
    printf 'AppStream %s (%s): section %s\n' "$release" "$when" "$release"
  fi
done < <(grep -o '<release [^>]*>' "$appstream")
if [ "$releases" -eq 0 ]; then
  printf 'NO-RELEASE in %s\n' "$appstream"
  fail=1
fi

if [ "$fail" -ne 0 ]; then
  printf 'changelog check: DIRTY\n'
  exit 1
fi
printf 'changelog check: clean\n'
exit 0
