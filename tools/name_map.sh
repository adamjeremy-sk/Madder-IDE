#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Writes a program's name map, its build ID and its functions' ranges and names, from which the
# guard names the functions of a crash note (src/project/name_map.h reads it).
set -u -o pipefail
export LC_ALL=C

# Usage: name_map.sh EXE OUT
# The first line of OUT is "vermilion-names 1 BUILD-ID", the ID as readelf -n shows it; then one
# line per function of EXE's code (nm's types t, T, w and W, with a size), "START SIZE NAME", START
# and SIZE in hex as nm prints them, NAME demangled, sorted by START. A function that starts
# inside the one before it (another name of the same code, as a C++ constructor has) is left out,
# so no two overlap. A name longer than 4096 bytes (the most the guard reads) is cut to 4093, the
# bytes above 127 at its new end dropped (so no character is left cut in two), and "..." added. OUT is written through a temporary file beside it and renamed. Exit: 0; 1 when
# EXE has no build ID or a tool fails, OUT untouched; 2 for a wrong usage. NM and READELF may name
# the tools (by default nm and readelf).

if [ "$#" -ne 2 ]; then
  printf 'usage: name_map.sh EXE OUT\n' >&2
  exit 2
fi
exe=$1
out=$2
nm_tool=${NM:-nm}
readelf_tool=${READELF:-readelf}

id=$("$readelf_tool" -n "$exe" 2>/dev/null | awk '$1 == "Build" && $2 == "ID:" {print $3; exit}')
case "$id" in
'' | *[!0-9a-f]*)
  printf 'name_map.sh: %s has no build ID\n' "$exe" >&2
  exit 1
  ;;
esac

tmp=$(mktemp "$out.XXXXXX") || exit 1
trap 'rm -f "$tmp"' EXIT
# hex() reads nm's lower-case hex digits; the values of a program's addresses fit awk's numbers.
{
  printf 'vermilion-names 1 %s\n' "$id"
  "$nm_tool" --defined-only --print-size --numeric-sort --demangle "$exe" | awk '
    function hex(s, i, v) {
      v = 0
      for (i = 1; i <= length(s); i++) v = v * 16 + index("0123456789abcdef", substr(s, i, 1)) - 1
      return v
    }
    NF >= 4 && $3 ~ /^[tTwW]$/ {
      start = hex($1)
      size = hex($2)
      if (size == 0 || start < end) next
      end = start + size
      name = $0
      sub(/^[^ ]+ [^ ]+ [^ ] /, "", name)
      if (length(name) > 4096) {
        name = substr(name, 1, 4093)
        sub(/[\200-\377]+$/, "", name)
        name = name "..."
      }
      print $1, $2, name
    }'
} >"$tmp" || exit 1
chmod 0644 "$tmp" && mv -f "$tmp" "$out" || exit 1
trap - EXIT
