#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that the newest entry of debian/changelog is for the program's version.
set -u -o pipefail

# Usage: check_changelog.sh CHANGELOG VERSION
# The first line, "vermilion (UPSTREAM-REVISION) DISTRIBUTION; ...", must name VERSION as UPSTREAM
# (the Debian revision is everything after the last "-"). Exits 77 (a skip for ctest) when there is
# no changelog: a tree unpacked from a release's source tarball has no debian/.

if [ "$#" -ne 2 ]; then
  printf 'usage: check_changelog.sh CHANGELOG VERSION\n'
  exit 2
fi
file=$1
version=$2

if [ ! -f "$file" ]; then
  printf 'SKIP there is no %s\n' "$file"
  exit 77
fi
first=$(head -n 1 "$file")
full=$(printf '%s\n' "$first" | sed -n 's/^vermilion (\([^)]*\)) .*/\1/p')
if [ -z "$full" ]; then
  printf 'BAD-FIRST-LINE %s\n' "$first"
  exit 1
fi
upstream=${full%-*}
if [ "$upstream" != "$version" ]; then
  printf 'CHANGELOG %s, but the version is %s\n' "$full" "$version"
  exit 1
fi
printf 'changelog %s: version %s\n' "$full" "$version"
exit 0
