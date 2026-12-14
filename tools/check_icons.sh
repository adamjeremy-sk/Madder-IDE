#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that a program carries its icon in all seven sizes, as PNG images, under its own
# application ID, where GtkApplication looks for it. Skips (77) without gresource (libglib2.0-bin).
set -u -o pipefail

if [ "$#" -ne 2 ]; then
  printf 'usage: %s PROGRAM APPLICATION_ID\n' "$0" >&2
  exit 2
fi
program=$1
id=$2
if ! command -v gresource >/dev/null; then
  printf 'skip: gresource is not installed\n'
  exit 77
fi

# The resource path of the application ID: its dots become slashes.
base=/${id//.//}
listed=$(gresource list "$program") || exit 1
png=$(printf '\211PNG\r\n\032\n' | od -An -tx1)
fail=0
for size in 16 24 32 48 64 128 256; do
  path="$base/icons/${size}x${size}/apps/$id.png"
  if ! grep -qxF "$path" <<<"$listed"; then
    printf 'FAIL %s: not in the program\n' "$path"
    fail=1
  elif [ "$(gresource extract "$program" "$path" | head -c 8 | od -An -tx1)" != "$png" ]; then
    printf 'FAIL %s: not a PNG image\n' "$path"
    fail=1
  else
    printf 'ok   %s\n' "$path"
  fi
done
exit "$fail"
