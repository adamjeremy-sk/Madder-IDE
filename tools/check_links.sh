#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that a program links no library and no code that it must not hold.
set -u -o pipefail

# Usage: check_links.sh [--no-gui] PROGRAM [LIBRARY.a ...]
# Fails when PROGRAM needs VTE, libsoup, libsecret or expat, or defines a strong symbol of one of
# the static libraries named after it. Enchant 2 (spell checking, LB-34) is allowed. With --no-gui
# the libraries it must not need are GTK, GDK, Pango, GtkSourceView and VTE instead (the guard,
# which needs expat through the project library). Weak symbols (copies of templates and inline
# functions) are left out: any program may hold its own copy of them. A library built with link-time
# optimisation, as in the package build, is named as not checked: the optimisation makes a program's
# own functions local, so nm finds none of the library's in it whatever it holds (LB-29).

no_gui=0
if [ "${1-}" = "--no-gui" ]; then
  no_gui=1
  shift
fi
if [ "$#" -lt 1 ]; then
  printf 'usage: check_links.sh [--no-gui] PROGRAM [LIBRARY.a ...]\n'
  exit 2
fi

for tool in readelf nm; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    printf 'SKIP %s not installed\n' "$tool"
    exit 77
  fi
done

program=$1
shift
for f in "$program" "$@"; do
  if [ ! -r "$f" ]; then
    printf 'MISSING-FILE %s\n' "$f"
    exit 2
  fi
done

# The strong global symbols a file defines (nm types A, B, C, D, G, R, S and T), sorted.
strong_symbols() {
  nm --defined-only --extern-only "$1" 2>/dev/null |
    awk 'NF >= 3 && $2 ~ /^[ABCDGRST]$/ {print $3}' | LC_ALL=C sort -u
}

# Whether a library's objects were built with link-time optimisation: it leaves sections in them.
built_with_lto() {
  [ "$(readelf -SW "$1" 2>/dev/null | grep -c '[.]gnu[.]lto_')" -gt 0 ]
}

needed=$(readelf -d "$program" 2>/dev/null | awk '/\(NEEDED\)/ {gsub(/[][]/, "", $NF); print $NF}')
if [ -z "$needed" ]; then
  printf 'NO-NEEDED %s (not a dynamically linked program)\n' "$program"
  exit 2
fi
printf 'needs: %s\n' "$(printf '%s\n' "$needed" | paste -sd ' ')"

forbidden=0
while IFS= read -r lib; do
  if [ "$no_gui" -eq 1 ]; then
    case "$lib" in
    libgtk-* | libgdk-* | libpango* | libgtksourceview-* | libvte-*) ;;
    *) continue ;;
    esac
  else
    case "$lib" in
    libvte-* | libsoup-* | libsecret-* | libexpat.*) ;;
    *) continue ;;
    esac
  fi
  printf 'FORBIDDEN-LIBRARY %s\n' "$lib"
  forbidden=$((forbidden + 1))
done < <(printf '%s\n' "$needed")

program_symbols=$(strong_symbols "$program")
if [ -z "$program_symbols" ]; then
  printf 'NO-SYMBOLS %s (stripped?)\n' "$program"
  exit 2
fi

foreign=0
unchecked=0
for archive in "$@"; do
  archive_symbols=$(strong_symbols "$archive")
  if [ -z "$archive_symbols" ]; then
    printf 'NO-SYMBOLS %s\n' "$archive"
    exit 2
  fi
  hits=$(LC_ALL=C comm -12 <(printf '%s\n' "$archive_symbols") <(printf '%s\n' "$program_symbols"))
  total=$(printf '%s\n' "$archive_symbols" | grep -c .)
  count=0
  if [ -n "$hits" ]; then
    count=$(printf '%s\n' "$hits" | grep -c .)
    printf '%s\n' "$hits" | sed "s|^|FOREIGN-SYMBOL ${archive##*/} |"
  elif built_with_lto "$archive"; then
    printf '%s: built with link-time optimisation, its symbols are not checked\n' "${archive##*/}"
    unchecked=$((unchecked + 1))
    continue
  fi
  printf '%s: strong symbols %d, in the program %d\n' "${archive##*/}" "$total" "$count"
  foreign=$((foreign + count))
done

if [ "$forbidden" -eq 0 ] && [ "$foreign" -eq 0 ]; then
  if [ "$unchecked" -gt 0 ]; then
    printf 'link check: clean (the libraries it needs; symbols not checked: %d)\n' "$unchecked"
  else
    printf 'link check: clean\n'
  fi
  exit 0
fi
printf 'link check: DIRTY\n'
exit 1
