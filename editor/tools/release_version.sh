#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Sets a release's version in CMake, debian/changelog and the AppStream file, from its changelog.
set -u -o pipefail

# Usage: release_version.sh ROOT VERSION DATE
# VERSION is X.Y.Z, or X.Y.Z~alphaN, ~betaN or ~rcN for a pre-release; DATE is YYYY-MM-DD. The
# first section of ROOT/docs/CHANGELOG.md must be "## VERSION (DATE)": the release's notes, written
# before. Then, each only when it is not done yet (a second run changes nothing):
# - CMakeLists.txt: X.Y.Z in project(), the "~..." part in VERMILION_VERSION_SUFFIX;
# - the AppStream file: a newest release VERSION of DATE ("stable", or "development" for a
#   pre-release), and every screenshot taken from the release's tag (v and the version, with "-"
#   for "~");
# - debian/changelog: an entry VERSION-1 on top, its items the changelog section's, its maintainer
#   line the newest entry's, dated DATE at midnight.
# Prints one line per file. Exits 1, changing nothing, when an input is wrong.

if [ "$#" -ne 3 ]; then
  printf 'usage: release_version.sh ROOT VERSION DATE\n'
  exit 2
fi
root=$1
version=$2
date=$3
cmake="$root/CMakeLists.txt"
debian="$root/debian/changelog"
appstream="$root/src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.metainfo.xml"
notes="$root/docs/CHANGELOG.md"

fail() {
  printf '%s\n' "$1"
  exit 1
}

[[ "$version" =~ ^([0-9]+\.[0-9]+\.[0-9]+)(~(alpha|beta|rc)[0-9]+)?$ ]] ||
  fail "BAD-VERSION $version: X.Y.Z or X.Y.Z~alphaN, ~betaN, ~rcN"
base=${BASH_REMATCH[1]}
suffix=${BASH_REMATCH[2]}
if ! [[ "$date" =~ ^[0-9]{4}-[0-9]{2}-[0-9]{2}$ ]] || ! date -d "$date" +%F >/dev/null 2>&1; then
  fail "BAD-DATE $date: YYYY-MM-DD"
fi
for file in "$cmake" "$debian" "$appstream" "$notes"; do
  [ -f "$file" ] || fail "MISSING $file"
done
tag="v${version//\~/-}"
type=stable
[ -n "$suffix" ] && type=development

# The release's notes: the changelog's first section, which must be this one.
first=$(grep -m 1 '^## ' "$notes")
[ "$first" = "## $version ($date)" ] ||
  fail "NO-SECTION docs/CHANGELOG.md starts with \"$first\", not \"## $version ($date)\""
items=$(awk '/^## /{n++; next} n==1 && /^### /{kind=substr($0,5); next}
  n==1 && /^- /{print kind ": " substr($0,3)}' "$notes" | tr -d '`')
[ -n "$items" ] || fail "EMPTY-SECTION ## $version ($date)"

# Never a version below the newest one in debian/changelog.
current=$(head -n 1 "$debian" | sed -n 's/^vermilion (\([^)]*\)-[^-)]*) .*/\1/p')
[ -n "$current" ] || fail "BAD-FIRST-LINE of $debian"
if [ "$current" != "$version" ] && command -v dpkg >/dev/null 2>&1 &&
  ! dpkg --compare-versions "$version" gt "$current"; then
  fail "LOWER-VERSION $version is not above $current"
fi

# CMake: one project() line and one suffix line.
if [ "$(grep -c '^project(vermilion VERSION [0-9.]* LANGUAGES CXX)$' "$cmake")" -ne 1 ] ||
  [ "$(grep -c '^set(VERMILION_VERSION_SUFFIX "[^"]*")$' "$cmake")" -ne 1 ]; then
  fail "BAD-CMAKE: no single project() or VERMILION_VERSION_SUFFIX line in $cmake"
fi
# AppStream: a first <release> line to put the new one above.
grep -q -m 1 '^    <release version="' "$appstream" ||
  fail "BAD-APPSTREAM: no <release> in $appstream"

maintainer=$(grep -m 1 '^ -- ' "$debian" | sed 's/^ -- \(.*>\)  .*/\1/')
[ -n "$maintainer" ] || fail "BAD-MAINTAINER in $debian"
stamp=$(LC_ALL=C date -d "$date 00:00" -R)

before=$(cat "$cmake")
sed -i -e "s/^project(vermilion VERSION [0-9.]* /project(vermilion VERSION $base /" \
  -e "s/^set(VERMILION_VERSION_SUFFIX \"[^\"]*\")\$/set(VERMILION_VERSION_SUFFIX \"$suffix\")/" \
  "$cmake"
if [ "$before" = "$(cat "$cmake")" ]; then
  printf 'cmake %s already\n' "$version"
else
  printf 'cmake %s\n' "$version"
fi

newest=$(grep -o -m 1 '<release version="[^"]*"' "$appstream" | sed 's/.*version="//; s/"$//')
if [ "$newest" = "$version" ]; then
  printf 'appstream %s already\n' "$version"
else
  awk -v line="    <release version=\"$version\" date=\"$date\" type=\"$type\"/>" \
    '!done && /^    <release version="/ { print line; done = 1 } { print }' "$appstream" \
    >"$appstream.new" || fail "WRITE-FAILED $appstream"
  mv "$appstream.new" "$appstream" || fail "WRITE-FAILED $appstream"
  printf 'appstream %s %s\n' "$version" "$type"
fi
sed -i "s|/Vermilion-Editor/v[^/]*/res/github/|/Vermilion-Editor/$tag/res/github/|g" "$appstream"

if [ "$current" = "$version" ]; then
  printf 'debian %s-1 already\n' "$version"
  exit 0
fi
{
  printf 'vermilion (%s-1) UNRELEASED; urgency=medium\n\n' "$version"
  printf '  * Vermilion Editor %s.\n' "$version"
  # Each item wrapped at 72 columns: "  * " on its first line, four spaces on the others.
  printf '%s\n' "$items" | while IFS= read -r item; do
    printf '%s\n' "$item" | fold -s -w 68 | sed -e 's/ *$//' -e '1s/^/  * /' -e '2,$s/^/    /'
  done
  printf '\n -- %s  %s\n\n' "$maintainer" "$stamp"
  cat "$debian"
} >"$debian.new" || fail "WRITE-FAILED $debian"
mv "$debian.new" "$debian" || fail "WRITE-FAILED $debian"
printf 'debian %s-1\n' "$version"
