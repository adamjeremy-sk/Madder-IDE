#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Writes the light editor's .tar.gz: its install from a build folder, install.sh, README, LICENSE.
set -u -o pipefail

# Usage: make_tarball.sh BUILD_DIR OUT_DIR
# Installs the component `vermilion` of BUILD_DIR into a temporary folder (DESTDIR set, so the
# install refreshes no cache, and --strip), names the folder after the version the installed
# program prints (a ~ becomes a -, as in a tag), adds install.sh, README.md and LICENSE, and
# writes OUT_DIR/<folder>-linux-<machine>.tar.gz with the entries sorted, owned by 0/0 and
# writable by their owner only (755 or 644, whatever the umask), dated with SOURCE_DATE_EPOCH when
# it is set and not empty: the same build folder always gives the same bytes. It prints the path
# of the file and nothing else.

if [ "$#" -ne 2 ]; then
  printf 'usage: make_tarball.sh BUILD_DIR OUT_DIR\n'
  exit 2
fi
build=$1
out_dir=$2
cmake=${CMAKE:-cmake}
root=$(cd "$(dirname "$0")/.." && pwd -P) || exit 2

work=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-tarball.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT

# The install, under a DESTDIR so the install's code block refreshes no cache.
if ! install_out=$(DESTDIR="$work/dest" "$cmake" --install "$build" --prefix /vermilion \
  --component vermilion --strip 2>&1); then
  printf '%s\n' "$install_out"
  printf 'INSTALL-FAILED %s\n' "$build"
  exit 1
fi

# The version is what the installed program prints; it needs no display.
version_line=$("$work/dest/vermilion/bin/vermilion" --version 2>&1)
case $version_line in
  "Vermilion Editor "*) version=${version_line#Vermilion Editor } ;;
  *)
    printf 'NO-VERSION from the built program: %s\n' "$version_line"
    exit 1
    ;;
esac

# The folder and the three files that are not part of the install.
folder="vermilion-${version//\~/-}"
mv "$work/dest/vermilion" "$work/$folder" || exit 1
cp "$root/src/apps/vermilion/install.sh" "$work/$folder/install.sh" || exit 1
chmod 755 "$work/$folder/install.sh" || exit 1
cp "$root/README.md" "$work/$folder/README.md" || exit 1
cp "$root/LICENSE" "$work/$folder/LICENSE" || exit 1
chmod 644 "$work/$folder/README.md" "$work/$folder/LICENSE" || exit 1

# The file: sorted, owned by 0/0, modes 755 or 644 (the umask can leave a folder writable by
# all), dated when SOURCE_DATE_EPOCH is set and not empty.
mkdir -p "$out_dir" || exit 1
file="$out_dir/$folder-linux-$(uname -m).tar.gz"
tar_args=(--sort=name --owner=0 --group=0 --numeric-owner '--mode=u=rwX,go=rX')
if [ -n "${SOURCE_DATE_EPOCH:-}" ]; then
  tar_args+=(--mtime="@$SOURCE_DATE_EPOCH")
fi
tar_args+=(-cf - "$folder")
if ! (cd "$work" && tar "${tar_args[@]}" | gzip -n) >"$file.new"; then
  rm -f "$file.new"
  printf 'TAR-FAILED %s\n' "$file"
  exit 1
fi
mv -f "$file.new" "$file" || exit 1
printf '%s\n' "$file"
