#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Sets the newest debian/changelog entry of an unpacked source tree for one Ubuntu release.
set -u -o pipefail

# Usage: debian_series.sh SOURCE_DIR SERIES
# SERIES is noble (24.04), resolute (26.04) or stonking (26.10). The first line of
# SOURCE_DIR/debian/changelog, "vermilion (VERSION) DISTRIBUTION; ...", becomes
# "vermilion (VERSION~ubuntuNN.NN.1) SERIES; ...": each release gets a version of its own (the PPA
# refuses the same version twice), and a newer Ubuntu release sorts above an older one.

if [ "$#" -ne 2 ]; then
  printf 'usage: debian_series.sh SOURCE_DIR SERIES\n'
  exit 2
fi
file="$1/debian/changelog"
series=$2
case "$series" in
noble) number=24.04 ;;
resolute) number=26.04 ;;
stonking) number=26.10 ;;
*)
  printf 'UNKNOWN-SERIES %s (noble, resolute or stonking)\n' "$series"
  exit 2
  ;;
esac

first=$(head -n 1 "$file") || exit 1
version=$(printf '%s\n' "$first" | sed -n 's/^vermilion (\([^)]*\)) [^;]*; .*/\1/p')
case "$version" in
"" | *~ubuntu*)
  printf 'BAD-FIRST-LINE %s\n' "$first"
  exit 1
  ;;
esac
new="vermilion ($version~ubuntu$number.1) $series; ${first#*; }"
{ printf '%s\n' "$new" && tail -n +2 "$file"; } >"$file.new" && mv "$file.new" "$file" || exit 1
printf '%s\n' "$new"
