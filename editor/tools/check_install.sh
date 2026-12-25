#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks the install of the light editor: its exact files, and the caches of a direct install.
set -u -o pipefail

# Usage: check_install.sh CMAKE BUILD_DIR
# Installs the component `vermilion` three times into a temporary folder: as a package build does
# (DESTDIR set, prefix /usr), which must give exactly the files below and refresh no cache; straight
# into an empty prefix, which must also give that prefix's MIME cache (when update-desktop-database
# is installed) but no icon cache; and into a prefix that already has an icon cache, which must be
# rebuilt with the editor's icons (when gtk-update-icon-cache is installed). Installing the
# component leaves the build folder's install_manifest.txt alone (it writes
# install_manifest_vermilion.txt).

if [ "$#" -ne 2 ]; then
  printf 'usage: check_install.sh CMAKE BUILD_DIR\n'
  exit 2
fi
cmake=$1
build=$2
id=io.github.adamjeremy_sk.Vermilion

expected='bin/vermilion
share/applications/io.github.adamjeremy_sk.Vermilion.desktop
share/icons/hicolor/128x128/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/16x16/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/24x24/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/256x256/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/32x32/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/48x48/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/64x64/apps/io.github.adamjeremy_sk.Vermilion.png
share/locale/de/LC_MESSAGES/vermilion.mo
share/locale/es/LC_MESSAGES/vermilion.mo
share/locale/fr/LC_MESSAGES/vermilion.mo
share/locale/id/LC_MESSAGES/vermilion.mo
share/locale/pt_BR/LC_MESSAGES/vermilion.mo
share/locale/ru/LC_MESSAGES/vermilion.mo
share/man/man1/vermilion.1
share/metainfo/io.github.adamjeremy_sk.Vermilion.metainfo.xml'

work=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-install.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT

# The files and links under a folder, relative to it, sorted.
files_under() {
  (cd "$1" && find . \( -type f -o -type l \) | sed 's|^\./||' | LC_ALL=C sort)
}

# Compares two sorted lists; prints the difference under a title and returns 1 when they differ.
same_files() {
  if [ "$2" != "$3" ]; then
    printf 'FILES-DIFFER %s (< expected, > installed)\n' "$1"
    diff <(printf '%s\n' "$2") <(printf '%s\n' "$3")
    return 1
  fi
  return 0
}

# Installs the component; the arguments before CMAKE are environment settings for it.
install_into() {
  local title=$1 prefix=$2
  shift 2
  if ! out=$(env "$@" "$cmake" --install "$build" --prefix "$prefix" \
    --component vermilion 2>&1); then
    printf '%s\n' "$out"
    printf 'INSTALL-FAILED %s\n' "$title"
    exit 1
  fi
}

fail=0

# 1. As a package build installs: DESTDIR set, prefix /usr. Nothing may land outside /usr, and no
# cache may be refreshed: stand-ins for update-desktop-database and the icon cache tools, first on
# the PATH, only note a call, so the system's own caches are never touched.
mkdir -p "$work/shim" || exit 2
for tool in update-desktop-database gtk-update-icon-cache gtk4-update-icon-cache; do
  printf '#!/bin/sh\necho "$(basename "$0") $*" >> "$(dirname "$0")/../shim.log"\n' \
    >"$work/shim/$tool"
  chmod +x "$work/shim/$tool"
done
install_into 'with DESTDIR' /usr DESTDIR="$work/dest" PATH="$work/shim:$PATH"
got=$(files_under "$work/dest" | sed 's|^usr/||')
same_files 'with DESTDIR' "$expected" "$got" || fail=1
if [ -e "$work/shim.log" ]; then
  printf 'CACHE-REFRESHED with DESTDIR: %s\n' "$(cat "$work/shim.log")"
  fail=1
fi
if [ ! -x "$work/dest/usr/bin/vermilion" ]; then
  printf 'NOT-EXECUTABLE usr/bin/vermilion\n'
  fail=1
fi

# 2. Straight into an empty prefix, as `cmake --install build --prefix ~/.local` does: the MIME
# cache lists the entry for its types, and no icon cache is created.
install_into 'into a prefix' "$work/prefix" -u DESTDIR
got=$(files_under "$work/prefix")
if command -v update-desktop-database >/dev/null 2>&1; then
  want=$(printf '%s\nshare/applications/mimeinfo.cache\n' "$expected" | LC_ALL=C sort)
  same_files 'into a prefix' "$want" "$got" || fail=1
  for type in text/plain application/x-zerosize; do
    if ! grep -qs "^$type=.*$id\\.desktop;" "$work/prefix/share/applications/mimeinfo.cache"; then
      printf 'NOT-IN-CACHE %s\n' "$type"
      fail=1
    fi
  done
else
  printf 'NOTE update-desktop-database is not installed: the MIME cache is not checked\n'
  same_files 'into a prefix' "$expected" "$got" || fail=1
fi

# 3. Into a prefix that already has an icon cache, made before the install from one stand-in icon
# (the tool writes no cache for a folder without icons) and so without the editor's: the install
# rebuilds it.
icon_tool=$(command -v gtk-update-icon-cache || command -v gtk4-update-icon-cache)
if [ -n "$icon_tool" ]; then
  hicolor="$work/cached/share/icons/hicolor"
  mkdir -p "$hicolor/16x16/apps" && : >"$hicolor/16x16/apps/vermilion-check-stale.png" || exit 2
  "$icon_tool" -q -t -f "$hicolor" || exit 2
  if [ ! -f "$hicolor/icon-theme.cache" ] || grep -qa "$id" "$hicolor/icon-theme.cache"; then
    printf 'NO-STALE-CACHE before the install\n'
    exit 2
  fi
  install_into 'into a prefix with an icon cache' "$work/cached" -u DESTDIR
  if ! grep -qa "$id" "$hicolor/icon-theme.cache"; then
    printf 'NOT-IN-ICON-CACHE %s\n' "$id"
    fail=1
  fi
else
  printf 'NOTE gtk-update-icon-cache is not installed: the icon cache is not checked\n'
fi

if [ "$fail" -eq 0 ]; then
  printf 'install check: clean\n'
  exit 0
fi
printf 'install check: DIRTY\n'
exit 1
