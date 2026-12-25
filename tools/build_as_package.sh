#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Builds and tests Madder with the flags Ubuntu gives a package, and fails on any warning.
set -u -o pipefail

# Usage: tools/build_as_package.sh BUILD_DIR        (a folder that does not exist yet)
# As dpkg and debhelper build the editor's package (editor/debian/rules): dpkg's own flags with all
# of its hardening, link-time optimisation where the release turns it on, warnings not errors, and
# the tests without a display, so those that need one skip. Writes the build's output to
# BUILD_DIR/build.log too. Exit: 0; 1 when the build, a test or the look for warnings fails; 2 for a
# wrong usage or without dpkg-buildflags.

if [ "$#" -ne 1 ] || [ -e "$1" ]; then
  printf 'usage: build_as_package.sh BUILD_DIR (a folder that does not exist yet)\n' >&2
  exit 2
fi
if ! command -v dpkg-buildflags >/dev/null 2>&1; then
  printf 'build_as_package.sh: dpkg-buildflags is not installed (package dpkg-dev)\n' >&2
  exit 2
fi
build=$1
source=$(cd "$(dirname "$0")/.." && pwd -P) || exit 2
jobs=$(nproc)
export DEB_BUILD_MAINT_OPTIONS=hardening=+all LC_ALL=C.UTF-8
flags=$(dpkg-buildflags --export=sh) && eval "$flags" || exit 2
printf 'CXXFLAGS=%s\nLDFLAGS=%s\n' "$CXXFLAGS" "$LDFLAGS"
unset DISPLAY WAYLAND_DISPLAY

mkdir -p "$build" || exit 2
{
  cmake -S "$source" -B "$build" -DCMAKE_BUILD_TYPE=None -DCMAKE_INSTALL_PREFIX=/usr \
    -DCMAKE_CXX_FLAGS="$CXXFLAGS $CPPFLAGS" -DCMAKE_C_FLAGS="$CFLAGS $CPPFLAGS" \
    -DVERMILION_WARNINGS_AS_ERRORS=OFF &&
    cmake --build "$build" --parallel "$jobs"
} 2>&1 | tee "$build/build.log" || exit 1
if grep -n ': warning: ' "$build/build.log"; then
  printf 'build_as_package.sh: the build printed the warnings above\n'
  exit 1
fi
ctest --test-dir "$build" --output-on-failure --timeout 120 --parallel "$jobs" || exit 1
printf 'build_as_package.sh: built and tested, no warning\n'
