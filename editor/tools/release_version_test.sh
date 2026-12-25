#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Tests tools/release_version.sh on copies of the repository's version files.
set -u -o pipefail

# Usage: release_version_test.sh SOURCE_DIR
# Each case copies CMakeLists.txt, debian/changelog, the AppStream file and docs/CHANGELOG.md into a
# throw-away folder, adds a changelog section, runs release_version.sh there and checks the files,
# with the repository's own checks of them where they run (dpkg-parsechangelog, appstreamcli).
# Exits 77 (a skip for ctest) without debian/, as in a tree from a release's source tarball.

if [ "$#" -ne 1 ]; then
  printf 'usage: release_version_test.sh SOURCE_DIR\n'
  exit 2
fi
source=$1
script="$source/tools/release_version.sh"
if [ ! -f "$source/debian/changelog" ]; then
  # A tree unpacked from a release's source tarball has no debian/.
  printf 'SKIP there is no %s/debian/changelog\n' "$source"
  exit 77
fi
appstream=src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.metainfo.xml
root=$(mktemp -d) || exit 2
trap 'rm -rf "$root"' EXIT
fail=0

expect() {
  if [ "$2" = "$3" ]; then
    printf 'ok   %s\n' "$1"
  else
    printf 'FAIL %s\n--- got\n%s\n--- wanted\n%s\n' "$1" "$2" "$3"
    fail=1
  fi
}

# A fresh copy in $root/$1 whose changelog starts with the section "## $2 ($3)" holding $4.
copy() {
  local dir="$root/$1" section
  mkdir -p "$dir/debian" "$dir/docs" "$dir/src/apps/vermilion"
  for file in CMakeLists.txt debian/changelog "$appstream" docs/CHANGELOG.md; do
    cp "$source/$file" "$dir/$file"
  done
  section=$(printf '## %s (%s)\n%s\n\n' "$2" "$3" "$4")
  awk -v s="$section" '!done && /^## / { print s; print ""; done = 1 } { print }' \
    "$source/docs/CHANGELOG.md" >"$dir/docs/CHANGELOG.md"
}

# shellcheck disable=SC2016 # the backticks are the changelog's own
items='### Fixed
- `vermilion --revert-default` keeps the mode of `mimeapps.list` and writes through a symbolic link to it, as dotfile managers keep it, instead of replacing the link with a plain file.
- A short fix.
### Changed
- One change.'

copy release 9.9.9 2099-01-02 "$items"
dir="$root/release"
out=$(TZ=UTC "$script" "$dir" 9.9.9 2099-01-02)
expect "release: exit and output" "$? $out" "0 cmake 9.9.9
appstream 9.9.9 stable
debian 9.9.9-1"
expect "release: cmake" "$(grep -E '^(project|set\(VERMILION_VERSION_SUFFIX)' "$dir/CMakeLists.txt")" \
  'project(vermilion VERSION 9.9.9 LANGUAGES CXX)
set(VERMILION_VERSION_SUFFIX "")'
expect "release: appstream release" "$(grep -m 2 '<release ' "$dir/$appstream" | head -n 1)" \
  '    <release version="9.9.9" date="2099-01-02" type="stable"/>'
expect "release: screenshots from the tag" \
  "$(grep -c 'Vermilion-Editor/v9.9.9/res/github/' "$dir/$appstream")" \
  "$(grep -c '<image>' "$dir/$appstream")"
expect "release: debian entry" "$(head -n 12 "$dir/debian/changelog")" \
  "vermilion (9.9.9-1) UNRELEASED; urgency=medium

  * Vermilion Editor 9.9.9.
  * Fixed: vermilion --revert-default keeps the mode of mimeapps.list
    and writes through a symbolic link to it, as dotfile managers keep
    it, instead of replacing the link with a plain file.
  * Fixed: A short fix.
  * Changed: One change.

 -- $(grep -m 1 '^ -- ' "$source/debian/changelog" | sed 's/^ -- \(.*>\)  .*/\1/')  Fri, 02 Jan 2099 00:00:00 +0000

$(head -n 1 "$source/debian/changelog")"
expect "release: no line over 80 columns" "$(head -n 10 "$dir/debian/changelog" | awk 'length > 80')" ""
if command -v dpkg-parsechangelog >/dev/null 2>&1; then
  expect "release: dpkg-parsechangelog" "$(dpkg-parsechangelog -l "$dir/debian/changelog" -S Version)" \
    "9.9.9-1"
fi
"$source/tools/check_changelog.sh" "$dir/debian/changelog" 9.9.9 >/dev/null
expect "release: check_changelog.sh" "$?" 0
"$source/tools/check_changelog_md.sh" "$dir/docs/CHANGELOG.md" "$dir/debian/changelog" \
  "$dir/$appstream" 9.9.9 >/dev/null
expect "release: check_changelog_md.sh" "$?" 0
"$source/tools/check_appstream.sh" "$dir/$appstream" 9.9.9 >/dev/null
status=$?
[ "$status" -eq 77 ] && status=0
expect "release: check_appstream.sh" "$status" 0

cp -r "$dir" "$root/before-second"
out=$("$script" "$dir" 9.9.9 2099-01-02)
expect "second run: output" "$? $out" "0 cmake 9.9.9 already
appstream 9.9.9 already
debian 9.9.9-1 already"
expect "second run: nothing changed" "$(diff -r "$root/before-second" "$dir")" ""

copy pre 9.10.0~alpha1 2099-01-03 '### Added
- Projects.'
dir="$root/pre"
out=$("$script" "$dir" 9.10.0~alpha1 2099-01-03)
expect "pre-release: output" "$? $out" "0 cmake 9.10.0~alpha1
appstream 9.10.0~alpha1 development
debian 9.10.0~alpha1-1"
expect "pre-release: cmake" "$(grep -E '^(project|set\(VERMILION_VERSION_SUFFIX)' "$dir/CMakeLists.txt")" \
  'project(vermilion VERSION 9.10.0 LANGUAGES CXX)
set(VERMILION_VERSION_SUFFIX "~alpha1")'
expect "pre-release: screenshots from v9.10.0-alpha1" \
  "$(grep -c 'Vermilion-Editor/v9.10.0-alpha1/res/github/' "$dir/$appstream")" \
  "$(grep -c '<image>' "$dir/$appstream")"
"$source/tools/check_appstream.sh" "$dir/$appstream" 9.10.0~alpha1 >/dev/null
status=$?
[ "$status" -eq 77 ] && status=0
expect "pre-release: check_appstream.sh" "$status" 0

# Refusals: each leaves the copy as it was.
refuse() {
  local name=$1 want=$2 got
  shift 2
  cp -r "$root/case" "$root/case-before"
  got=$("$script" "$root/case" "$@")
  expect "$name: refused" "$? $(printf '%s\n' "$got" | cut -d ' ' -f 1)" "1 $want"
  expect "$name: nothing changed" "$(diff -r "$root/case-before" "$root/case")" ""
  rm -rf "$root/case-before"
}
copy case 9.9.9 2099-01-02 "$items"
refuse "no section for the version" NO-SECTION 9.9.8 2099-01-02
refuse "another date" NO-SECTION 9.9.9 2099-01-03
refuse "a bad version" BAD-VERSION 9.9 2099-01-02
refuse "a bad suffix" BAD-VERSION 9.9.9-rc1 2099-01-02
refuse "a bad date" BAD-DATE 9.9.9 2099-13-02
copy low 0.0.1 2099-01-02 "$items"
cp -r "$root/low" "$root/low-before"
got=$("$script" "$root/low" 0.0.1 2099-01-02)
expect "a lower version: refused" "$? $(printf '%s\n' "$got" | cut -d ' ' -f 1)" "1 LOWER-VERSION"
expect "a lower version: nothing changed" "$(diff -r "$root/low-before" "$root/low")" ""
copy empty 9.9.9 2099-01-02 ''
got=$("$script" "$root/empty" 9.9.9 2099-01-02)
expect "an empty section: refused" "$? $(printf '%s\n' "$got" | cut -d ' ' -f 1)" "1 EMPTY-SECTION"
"$script" "$root/case" 2>/dev/null >/dev/null
expect "usage" "$?" 2

exit "$fail"
