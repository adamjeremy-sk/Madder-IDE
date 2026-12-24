#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that a program refuses --make-default and --revert-default before GTK starts, changing
# nothing in its home, and that its --help names neither.
set -u -o pipefail

# The texts are compared with the English ones, whatever the language of the system.
export LC_ALL=C.UTF-8 LANGUAGE=

if [ "$#" -ne 1 ]; then
  printf 'usage: %s PROGRAM\n' "$0" >&2
  exit 2
fi
program=$1
name=$(basename "$program")
root=$(mktemp -d) || exit 2
trap 'rm -rf "$root"' EXIT

# A home of its own with no display, holding the user's default programs and the record of
# earlier ones, which the light editor's options would change.
export HOME="$root/home" XDG_CONFIG_HOME="$root/config" XDG_DATA_HOME="$root/data"
export XDG_STATE_HOME="$root/state" XDG_CACHE_HOME="$root/cache"
unset DISPLAY WAYLAND_DISPLAY
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME" "$XDG_STATE_HOME/vermilion" "$XDG_CACHE_HOME"
printf '[Default Applications]\ntext/plain=gedit.desktop\n' >"$XDG_CONFIG_HOME/mimeapps.list"
printf '[light]\nprevious_defaults=text/plain gedit.desktop\n' \
  >"$XDG_STATE_HOME/vermilion/state.ini"

# Every file and folder of the home, with its type, size and time.
listing() {
  (cd "$root" && find . -printf '%p %y %s %T@\n' | LC_ALL=C sort)
}
before=$(listing)

fail=0

# Passes when $2 (what happened) equals $3 (what should); $1 names the check.
expect() {
  if [ "$2" = "$3" ]; then
    printf 'ok   %s\n' "$1"
  else
    printf 'FAIL %s\n--- got\n%s\n--- wanted\n%s\n' "$1" "$2" "$3"
    fail=1
  fi
}

usage=$("$program" --help 2>/dev/null)
case "$usage" in
Usage:*--version*) printf 'ok   usage text\n' ;;
*)
  printf 'FAIL usage text:\n%s\n' "$usage"
  fail=1
  ;;
esac
case "$usage" in
*--make-default* | *--revert-default*)
  printf 'FAIL the usage names a default-program option:\n%s\n' "$usage"
  fail=1
  ;;
*) printf 'ok   the usage names neither option\n' ;;
esac

# Each option alone: nothing on standard output, status 1, and one line on standard error.
for option in --make-default --revert-default; do
  out=$("$program" "$option" 2>/dev/null; printf 'exit=%d' "$?")
  expect "$option: standard output and status" "$out" "exit=1"
  err=$("$program" "$option" 2>&1 >/dev/null; printf x)
  err=${err%x}
  expect "$option: standard error" "$err" \
    "$name has no $option: run vermilion $option instead."$'\n'
done

expect "the home is unchanged" "$(listing)" "$before"

exit "$fail"
