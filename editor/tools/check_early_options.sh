#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that a program answers --version, --help and -h at once and without a display.
set -u -o pipefail

# The texts are compared with the English ones, whatever the language of the system.
export LC_ALL=C.UTF-8 LANGUAGE=

if [ "$#" -ne 2 ]; then
  printf 'usage: %s PROGRAM VERSION_LINE\n' "$0" >&2
  exit 2
fi
program=$1
version_line=$2
# With no display, GTK would fail to start: the answers must come before it.
unset DISPLAY WAYLAND_DISPLAY

fail=0

# Passes when `$program $1` writes exactly $2 to standard output, nothing to standard error, and
# exits with 0.
check() {
  local out err status
  out=$("$program" "$1" 2>/dev/null; s=$?; printf x; exit "$s")
  status=$?
  out=${out%x}
  err=$("$program" "$1" 2>&1 >/dev/null)
  if [ "$status" -eq 0 ] && [ "$out" = "$2" ] && [ -z "$err" ]; then
    printf 'ok   %s\n' "$1"
  else
    printf 'FAIL %s: exit %d\n--- stdout\n%s--- stderr\n%s\n' "$1" "$status" "$out" "$err"
    fail=1
  fi
}

check --version "$version_line"$'\n'

# The usage is the program's own text: it starts with "Usage:" and names --version; -h prints
# the same.
usage=$("$program" --help 2>/dev/null; printf x)
usage=${usage%x}
case "$usage" in
Usage:*--version*) printf 'ok   usage text\n' ;;
*)
  printf 'FAIL usage text:\n%s\n' "$usage"
  fail=1
  ;;
esac
check --help "$usage"
check -h "$usage"

# An answer that cannot be written is an error, not a silent success.
if [ -w /dev/full ]; then
  "$program" --version >/dev/full 2>/dev/null
  status=$?
  if [ "$status" -eq 1 ]; then
    printf 'ok   --version into a full device\n'
  else
    printf 'FAIL --version into a full device: exit %d\n' "$status"
    fail=1
  fi
fi

exit "$fail"
