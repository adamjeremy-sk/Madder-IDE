#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks an AppStream file: its newest release and its screenshots match the version, and appstreamcli finds it valid.
set -u -o pipefail

# Usage: check_appstream.sh FILE VERSION
# The newest release (the first <release>) must be VERSION, and every screenshot must come from the
# release tag of VERSION ("v" and the version, "-" for "~", as git refuses "~" in a tag name), so
# that each release keeps its own pictures. Then appstreamcli must find no error and no warning
# (--no-net: the screenshots of a release not yet tagged cannot be fetched). Without appstreamcli,
# only the first two are checked, and the exit is 77 (a skip for ctest) when they pass.

if [ "$#" -ne 2 ]; then
  printf 'usage: check_appstream.sh FILE VERSION\n'
  exit 2
fi
file=$1
version=$2
tag="v${version//\~/-}"
base="https://raw.githubusercontent.com/adamjeremy-sk/Vermilion-Editor/$tag/"

fail=0
release=$(grep -o -m 1 '<release version="[^"]*"' "$file" | sed 's/.*version="//; s/"$//')
if [ "$release" = "$version" ]; then
  printf 'newest release %s\n' "$release"
else
  printf 'RELEASE %s, but the version is %s\n' "${release:-missing}" "$version"
  fail=1
fi
images=$(grep -o '<image>[^<]*</image>' "$file" | sed 's/<[^>]*>//g')
if [ -z "$images" ]; then
  printf 'NO-SCREENSHOT\n'
  fail=1
fi
while IFS= read -r image; do
  [ -n "$image" ] || continue
  case "$image" in
  "$base"*) printf 'screenshot %s\n' "$image" ;;
  *)
    printf 'SCREENSHOT %s is not under %s\n' "$image" "$base"
    fail=1
    ;;
  esac
done < <(printf '%s\n' "$images")

if [ "$fail" -ne 0 ]; then
  printf 'appstream check: DIRTY\n'
  exit 1
fi
if ! command -v appstreamcli >/dev/null 2>&1; then
  printf 'SKIP appstreamcli not installed\n'
  exit 77
fi
if ! appstreamcli validate --no-net "$file"; then
  printf 'appstream check: DIRTY\n'
  exit 1
fi
printf 'appstream check: clean\n'
exit 0
