#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that every .cpp and .h file under src and tests matches the committed .clang-format style.
set -u -o pipefail

# The project's layout is that of clang-format 18 (Ubuntu 24.04); other versions lay out some
# lines differently, so with no version 18 the check is skipped.
if command -v clang-format-18 >/dev/null 2>&1; then
  tool=clang-format-18
elif command -v clang-format >/dev/null 2>&1; then
  tool=clang-format
else
  printf 'SKIP clang-format not installed\n'
  exit 77
fi

version=$("$tool" --version)
printf '%s\n' "${version%%$'\n'*}"
major=$(printf '%s\n' "$version" | sed -n 's/.*version \([0-9][0-9]*\)\..*/\1/p' | head -n 1)
if [ "$major" != "18" ]; then
  printf 'SKIP the project is formatted with clang-format 18, not %s\n' "${major:-this version}"
  exit 77
fi

status=0
if [ "$#" -eq 0 ]; then
  cd "$(dirname "$0")/.." || exit 2
  find src tests -type f \( -name '*.cpp' -o -name '*.h' \) -print0 | LC_ALL=C sort -z | xargs -0 "$tool" --dry-run --Werror
  status=$?
else
  "$tool" --dry-run --Werror "$@"
  status=$?
fi

if [ "$status" -eq 0 ]; then
  printf 'format check: clean\n'
  exit 0
fi
printf 'format check: DIRTY\n'
exit 1
