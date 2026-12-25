#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Tests what the package's scripts (debian/config, postinst and postrm) do with the PPA's source and
# its apt pin: added, written again, removed, and left alone where a person wrote them.
set -u -o pipefail

# Usage: check_ppa_files.sh SOURCE_DIR
# Runs copies of the three scripts whose paths under /etc and /usr/share lead into a temporary
# folder, with a debconf of its own that gives the answer written there. Exits 77 (a skip for
# ctest) where SOURCE_DIR has no debian folder, as in the source tarball.

if [ "$#" -ne 1 ]; then
  printf 'usage: check_ppa_files.sh SOURCE_DIR\n'
  exit 2
fi
if [ ! -f "$1/debian/postinst" ]; then
  printf 'SKIP no debian folder\n'
  exit 77
fi
root=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-ppa.XXXXXX") || exit 2
trap 'rm -rf "$root"' EXIT

sources=$root/etc/apt/sources.list.d
ours=$sources/adamjeremy-sk-ubuntu-vermilion-noble.sources
pin=$root/etc/apt/preferences.d/adamjeremy-sk-ubuntu-vermilion.pref
mark='# Added by the vermilion package; purging the package removes this file.'
fail=0

for script in config postinst postrm; do
  sed -e "s|/etc/|$root/etc/|g" -e "s|/usr/share/|$root/usr/share/|g" "$1/debian/$script" \
    >"$root/$script" || exit 2
done

# Passes when $2 (what happened) equals $3 (what should); $1 names the check.
expect() {
  if [ "$2" = "$3" ]; then
    printf 'ok   %s\n' "$1"
  else
    printf 'FAIL %s\n--- got\n%s\n--- wanted\n%s\n' "$1" "$2" "$3"
    fail=1
  fi
}

# An empty system of the release $1.
fresh() {
  rm -rf "$root/etc" "$root/usr"
  mkdir -p "$sources" "$root/etc/apt/preferences.d" "$root/usr/share/debconf" \
    "$root/usr/share/vermilion" || exit 2
  printf 'VERSION_CODENAME=%s\n' "$1" >"$root/etc/os-release"
  printf 'KEY\n\nEND\n' >"$root/usr/share/vermilion/ppa-signing-key.asc"
  printf 'db_get() { RET=$(cat "%s/etc/answer"); }\n' "$root" >"$root/usr/share/debconf/confmodule"
  printf 'db_input() { echo asked; }\ndb_go() { :; }\n' >>"$root/usr/share/debconf/confmodule"
}

# Installs or upgrades the package with the answer $1 (true or false), or purges it. Both print
# what the script prints, and its exit code when it is not 0.
install() {
  printf '%s\n' "$1" >"$root/etc/answer"
  sh "$root/postinst" configure 2>&1 || printf 'exit=%d\n' "$?"
}
purge() {
  sh "$root/postrm" purge 2>&1 || printf 'exit=%d\n' "$?"
}

# The text of a file, or "none".
text() {
  if [ -e "$1" ]; then cat "$1"; else printf 'none\n'; fi
}

entry='Types: deb
URIs: https://ppa.launchpadcontent.net/adamjeremy-sk/vermilion/ubuntu/
Suites: noble
Components: main
Signed-By:
 KEY
 .
 END'
pins='Package: *
Pin: release o=LP-PPA-adamjeremy-sk-vermilion
Pin-Priority: 1

Package: vermilion
Pin: release o=LP-PPA-adamjeremy-sk-vermilion
Pin-Priority: 500'
other='# My own.
Types: deb
URIs: https://example.org/ubuntu/
Suites: noble
Components: main'
other_pin='Package: foo
Pin: release o=example
Pin-Priority: 900'

# Passes when the source and the pin hold $2 and $3 ("none" for no file) and nothing else is there.
holds() {
  expect "$1: the source" "$(text "$ours")" "$2"
  expect "$1: the pin" "$(text "$pin")" "$3"
  expect "$1: no file left over" "$(find "$root/etc/apt" -name '*.new')" ''
}

fresh noble
expect 'Yes prints nothing' "$(install true)" ''
holds 'Yes' "$mark
$entry" "$mark
$pins"
expect 'the files can be read by all' "$(stat -c %a "$ours" "$pin" | sort -u)" 644
install true
holds 'an upgrade' "$mark
$entry" "$mark
$pins"
install false
holds 'No' none none
install true
purge
holds 'a purge' none none

fresh noble
install true
printf '\n%s\n' "$other" >>"$ours"
printf '\n%s\n' "$other_pin" >>"$pin"
install true
holds 'an upgrade with entries added' "$mark
$entry

$other" "$mark
$pins

$other_pin"
install false
holds 'No with entries added' "$mark

$other" "$mark

$other_pin"
install true
holds 'Yes again with entries added' "$mark
$entry

$other" "$mark
$pins

$other_pin"
purge
holds 'a purge with entries added' "$other" "$other_pin"

fresh noble
install true
for file in "$ours" "$pin"; do
  { printf '# A note of mine.\n\n'; cat "$file"; } | sed 's/$/\r/' >"$file.edited"
  mv "$file.edited" "$file"
done
install true
holds 'an upgrade after a line above and Windows line endings' "$mark
$entry

# A note of mine." "$mark
$pins

# A note of mine."
sed -i 's/$/\r/' "$ours" "$pin"
purge
holds 'a purge after them' '# A note of mine.' '# A note of mine.'

fresh noble
printf 'deb https://ppa.launchpadcontent.net/adamjeremy-sk/vermilion/ubuntu noble main\n' \
  >"$sources/mine.list"
install true
holds "the user's own source of the PPA" none "$mark
$pins"
expect 'and no question is asked' "$(sh "$root/config" configure)" ''

fresh noble
printf 'deb https://ppa.launchpadcontent.net/adamjeremy-sk/vermilion-testing/ubuntu noble main\n' \
  >"$sources/testing.list"
expect "a PPA whose name begins with this one's: the question is asked" \
  "$(sh "$root/config" configure)" asked
install true
holds "a PPA whose name begins with this one's" "$mark
$entry" "$mark
$pins"

fresh noble
printf '%s\n' "$other_pin" >"$pin"
expect 'a pin of that name that is not ours is named' "$(install true)" \
  "vermilion: $pin was not written by this package; it is left as it is."
holds 'a pin of that name that is not ours' "$mark
$entry" "$other_pin"
purge
holds 'a purge leaves it' none "$other_pin"

fresh jammy
install true
holds 'a release the PPA does not build for' none none
expect 'and no question is asked there' "$(sh "$root/config" configure)" ''

if [ "$fail" -eq 0 ]; then
  printf 'check_ppa_files: every check passed\n'
fi
exit "$fail"
