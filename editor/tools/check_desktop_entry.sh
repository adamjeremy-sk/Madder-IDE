#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks desktop entries with desktop-file-validate, which must print nothing, not even a hint.
set -u -o pipefail

# Usage: check_desktop_entry.sh FILE...
# A hint fails too: a missing main category, for one, is only a hint, yet it keeps the entry out
# of its section of the application menu. Exits 77 (a skip for ctest) without desktop-file-validate.

if [ "$#" -lt 1 ]; then
  printf 'usage: check_desktop_entry.sh FILE...\n'
  exit 2
fi
if ! command -v desktop-file-validate >/dev/null 2>&1; then
  printf 'SKIP desktop-file-validate not installed\n'
  exit 77
fi

fail=0
for f in "$@"; do
  out=$(desktop-file-validate "$f" 2>&1)
  status=$?
  if [ "$status" -eq 0 ] && [ -z "$out" ]; then
    printf 'valid %s\n' "$f"
  else
    printf '%s\n' "$out"
    printf 'INVALID %s (exit %d)\n' "$f" "$status"
    fail=1
  fi
done

if [ "$fail" -eq 0 ]; then
  printf 'desktop entry check: clean\n'
  exit 0
fi
printf 'desktop entry check: DIRTY\n'
exit 1
