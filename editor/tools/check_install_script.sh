#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks the .tar.gz and its install.sh: install, make default and uninstall in a home of its own.
set -u -o pipefail

# Usage: check_install_script.sh CMAKE BUILD_DIR VERSION
# Makes the .tar.gz of BUILD_DIR with tools/make_tarball.sh and checks its name and files, then runs
# its install.sh in a home of its own (HOME and the XDG folders in a temporary folder, no display;
# a stand-in dpkg-query says the package vermilion is installed when the file "deb" exists).
# Messages are checked as whole lines. In order: an install with no terminal; a reinstall with
# --make-default over a list naming a stale file and two files outside; --make-default failing;
# the question on a terminal (script(1); skipped where none can be made); the kept copy, which
# cannot install; --uninstall from it, then again; two programs that cannot run; the options.

# The texts are compared with the English ones, whatever the language of the system.
export LC_ALL=C.UTF-8 LANGUAGE=

if [ "$#" -ne 3 ]; then
  printf 'usage: check_install_script.sh CMAKE BUILD_DIR VERSION\n'
  exit 2
fi
export CMAKE=$1
build=$2
version=$3
tools=$(cd "$(dirname "$0")" && pwd -P) || exit 2
id=io.github.adamjeremy_sk.Vermilion
root=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-install-script.XXXXXX") || exit 2
trap 'rm -rf "$root"' EXIT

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

# Passes when the output $2 holds the text $3, or with $4 = no does not; $1 names the check.
has() {
  local held=yes
  grep -qF -- "$3" <<<"$2" || held=no
  if [ "$held" = "${4:-yes}" ]; then
    printf 'ok   %s\n' "$1"
  else
    printf 'FAIL %s: "%s" held: %s, in\n%s\n' "$1" "$3" "$held" "$2"
    fail=1
  fi
}

# Passes when the output $2 has the line $3, whole; $1 names the check.
line() {
  if grep -qxF -- "$3" <<<"$2"; then
    printf 'ok   %s\n' "$1"
  else
    printf 'FAIL %s: no line "%s" in\n%s\n' "$1" "$3" "$2"
    fail=1
  fi
}

# "yes" when the path $1 exists, else "no".
exists() {
  if [ -e "$1" ]; then printf yes; else printf no; fi
}

# Runs install.sh $1 with the further arguments, no terminal and the PATH in `path`: its output
# (standard output and error) in `out`, its exit status in `status`.
run() {
  local script=$1
  shift
  out=$(PATH="$path" "$script" "$@" </dev/null 2>&1)
  status=$?
}

# Runs install.sh $1 on a terminal of its own that receives the text $2: its output in `out`, its
# exit status in `status`.
run_on_terminal() {
  out=$(printf '%s' "$2" | PATH="$path" script -qec "$(printf '%q' "$1")" /dev/null 2>&1)
  status=$?
}

payload='bin/vermilion
share/applications/io.github.adamjeremy_sk.Vermilion.desktop
share/icons/hicolor/128x128/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/16x16/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/24x24/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/256x256/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/32x32/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/48x48/apps/io.github.adamjeremy_sk.Vermilion.png
share/icons/hicolor/64x64/apps/io.github.adamjeremy_sk.Vermilion.png
share/locale/de/LC_MESSAGES/vermilion.mo
share/locale/es/LC_MESSAGES/vermilion.mo
share/locale/fr/LC_MESSAGES/vermilion.mo
share/locale/id/LC_MESSAGES/vermilion.mo
share/locale/pt_BR/LC_MESSAGES/vermilion.mo
share/locale/ru/LC_MESSAGES/vermilion.mo
share/man/man1/vermilion.1
share/metainfo/io.github.adamjeremy_sk.Vermilion.metainfo.xml'

# 1. The .tar.gz, made under umask 000: its name, its files, their owner and modes.
if ! tarball=$(umask 000 && "$tools/make_tarball.sh" "$build" "$root/out" 2>&1); then
  printf '%s\nMAKE-TARBALL-FAILED\n' "$tarball"
  exit 1
fi
name="vermilion-${version//\~/-}"
expect "tarball: name" "$(basename "$tarball")" "$name-linux-$(uname -m).tar.gz"
expect "tarball: files" "$(tar -tzf "$tarball" | grep -v '/$' | LC_ALL=C sort)" \
  "$(printf '%s\nLICENSE\nREADME.md\ninstall.sh\n' "$payload" | sed "s|^|$name/|" | LC_ALL=C sort)"
expect "tarball: owner" "$(tar -tvzf "$tarball" | awk '{ print $2 }' | sort -u)" "0/0"
expect "tarball: modes" "$(tar -tvzf "$tarball" | cut -c 1-10 | LC_ALL=C sort -u | paste -sd ' ')" \
  "-rw-r--r-- -rwxr-xr-x drwxr-xr-x"
for run in 1 2; do
  SOURCE_DATE_EPOCH=1700000000 "$tools/make_tarball.sh" "$build" "$root/dated$run" \
    >/dev/null 2>&1 || exit 1
done
expect "tarball: the same bytes twice under SOURCE_DATE_EPOCH" \
  "$(cmp -s "$root/dated1/$(basename "$tarball")" "$root/dated2/$(basename "$tarball")"; echo $?)" 0
mkdir -p "$root/unpacked" && tar -xzf "$tarball" -C "$root/unpacked" || exit 2
folder="$root/unpacked/$name"

# A home of its own: install.sh and GIO read and write only here.
export HOME="$root/home" XDG_CONFIG_HOME="$root/home/.config"
export XDG_DATA_HOME="$root/home/.local/share" XDG_STATE_HOME="$root/home/.local/state"
export XDG_CACHE_HOME="$root/home/.cache" XDG_DATA_DIRS="$root/system"
export XDG_CONFIG_DIRS="$root/system-config" XDG_CURRENT_DESKTOP=Test GIO_USE_VFS=local
unset DISPLAY WAYLAND_DISPLAY
mkdir -p "$HOME" "$XDG_DATA_DIRS" "$XDG_CONFIG_DIRS" "$root/shim" || exit 2
printf '#!/bin/sh\nif [ -f "%s/deb" ]; then printf "install ok installed"; exit 0; fi\nexit 1\n' \
  "$root" >"$root/shim/dpkg-query" && chmod +x "$root/shim/dpkg-query" || exit 2
bin="$HOME/.local/bin"
data="$XDG_DATA_HOME"
keep="$data/vermilion"
list="$keep/installed-files"
mimeapps="$XDG_CONFIG_HOME/mimeapps.list"
installed=$({
  printf '%s\n' "$payload" | sed -e "s|^bin/|$bin/|" -e "s|^share/|$data/|"
  printf '%s\n' "$keep/install.sh"
} | LC_ALL=C sort)
updates_mime=$(exists "$(command -v update-desktop-database)")
[ "$updates_mime" = yes ] ||
  printf 'NOTE update-desktop-database is not installed: the MIME cache is not checked\n'
icon_tool=$(command -v gtk-update-icon-cache || command -v gtk4-update-icon-cache)
[ -n "$icon_tool" ] ||
  printf 'NOTE gtk-update-icon-cache is not installed: the icon cache is not checked\n'
icon_cache="$data/icons/hicolor/icon-theme.cache"

# 2. A first install: no terminal (so no question and no default), ~/.local/bin not on the PATH,
# no package.
path="$root/shim:$PATH"
run "$folder/install.sh"
expect "install: status" "$status" 0
expect "install: the list" "$(LC_ALL=C sort "$list" 2>/dev/null)" "$installed"
missing=$(while IFS= read -r file; do [ -f "$file" ] || printf '%s\n' "$file"; done <<<"$installed")
expect "install: every file is there" "$missing" ""
expect "install: modes" \
  "$(stat -c %a "$bin/vermilion" "$keep/install.sh" "$data/applications/$id.desktop")" "755
755
644"
expect "install: the program runs" "$("$bin/vermilion" --version 2>&1)" "Vermilion Editor $version"
line "install: PATH warning" "$out" "warning: $bin is not on your PATH, so the menu hides \
Vermilion and the command vermilion is not found; on Ubuntu, logging in again adds it."
has "install: no question without a terminal" "$out" "[y/N]" no
has "install: no package warning" "$out" "the package vermilion is also installed" no
line "install: summary" "$out" "Vermilion $version is installed in $HOME/.local."
line "install: how to remove" "$out" "To remove it: $keep/install.sh --uninstall"
expect "install: no default set" "$(exists "$mimeapps")" no
expect "install: no icon cache made" "$(exists "$icon_cache")" no
if [ "$updates_mime" = yes ]; then
  expect "install: the MIME cache lists the entry" \
    "$(grep -c "^text/plain=.*$id\\.desktop;" "$data/applications/mimeinfo.cache" 2>/dev/null)" 1
fi

# 3. A reinstall with --make-default, the package installed, ~/.local/bin still not on the PATH
# (GIO finds the entry only through the program on the PATH, so install.sh adds it for that run),
# over a list that also names a stale file of the install and two files outside it.
: >"$root/deb"
: >"$data/applications/old-vermilion.desktop"
: >"$root/outside" && : >"$HOME/outside"
printf '%s\n' "$data/applications/old-vermilion.desktop" "$root/outside" "$data/../../outside" \
  >>"$list"
inode=$(stat -c %i "$bin/vermilion")
run "$folder/install.sh" --make-default
expect "reinstall: status" "$status" 0
expect "reinstall: the list" "$(LC_ALL=C sort "$list" 2>/dev/null)" "$installed"
expect "reinstall: the stale file is gone" "$(exists "$data/applications/old-vermilion.desktop")" no
expect "reinstall: files outside stay" "$(exists "$root/outside") $(exists "$HOME/outside")" \
  "yes yes"
expect "reinstall: the program is a new file, not written over" \
  "$([ "$(stat -c %i "$bin/vermilion")" != "$inode" ] && printf new || printf same)" new
line "reinstall: package warning" "$out" "warning: the package vermilion is also installed; \
remove one: sudo apt remove vermilion, or $keep/install.sh --uninstall"
has "reinstall: make default ran" "$out" "Vermilion is the default for"
expect "reinstall: the default for text/plain" \
  "$(grep -cx "text/plain=$id\\.desktop" "$mimeapps" 2>/dev/null)" 1

# --make-default failing (a folder in place of mimeapps.list): a warning, and the install stays.
mv "$mimeapps" "$root/mimeapps-saved" && mkdir "$mimeapps" || exit 2
run "$folder/install.sh" --make-default
expect "make default fails: status" "$status" 0
line "make default fails: warning" "$out" \
  "warning: vermilion --make-default failed; the install itself is complete."
line "make default fails: summary" "$out" "Vermilion $version is installed in $HOME/.local."
rmdir "$mimeapps" && mv "$root/mimeapps-saved" "$mimeapps" || exit 2

# The question on a terminal, ~/.local/bin on the PATH: Enter is No, y is yes.
path="$bin:$root/shim:$PATH"
if script -qec true /dev/null </dev/null >/dev/null 2>&1; then
  run_on_terminal "$folder/install.sh" $'\n'
  expect "terminal, Enter: status" "$status" 0
  has "terminal, Enter: the question" "$out" "Make Vermilion your default text editor? [y/N]"
  has "terminal, Enter: no make default" "$out" "Vermilion is the default for" no
  has "terminal: no PATH warning" "$out" "is not on your PATH" no
  run_on_terminal "$folder/install.sh" $'y\n'
  expect "terminal, y: status" "$status" 0
  has "terminal, y: make default ran" "$out" "Vermilion is the default for"
else
  printf 'NOTE no terminal can be made here (script): the question is not checked\n'
fi

# 4. The kept copy has no program beside it: it cannot install.
run "$keep/install.sh"
expect "kept copy: install refused" "$status" 1
line "kept copy: why" "$out" "install.sh runs only from the unpacked .tar.gz folder, which \
holds bin/vermilion; to remove an install, run $keep/install.sh --uninstall."
expect "kept copy: the list stays" "$(LC_ALL=C sort "$list" 2>/dev/null)" "$installed"

# 5. --uninstall from the kept copy: the defaults reverted, every file and the list gone, the
# settings and the files outside kept.
mkdir -p "$XDG_CONFIG_HOME/vermilion" && : >"$XDG_CONFIG_HOME/vermilion/settings.ini" || exit 2
printf '%s\n' "$root/outside" "$data/../../outside" >>"$list"
if [ -n "$icon_tool" ]; then
  "$icon_tool" -q -t -f "$data/icons/hicolor" || exit 2
  grep -qa "$id" "$icon_cache" || exit 2
fi
run "$keep/install.sh" --uninstall
expect "uninstall: status" "$status" 0
has "uninstall: the lines of --revert-default show" "$out" "use the system's default again"
left=$(while IFS= read -r file; do [ -e "$file" ] && printf '%s\n' "$file"; done <<<"$installed")
expect "uninstall: no file left" "$left" ""
expect "uninstall: the list and its folder are gone" "$(exists "$list") $(exists "$keep")" "no no"
expect "uninstall: the defaults are reverted" "$(grep -cF "$id.desktop" "$mimeapps")" 0
expect "uninstall: the settings stay" "$(exists "$XDG_CONFIG_HOME/vermilion/settings.ini")" yes
expect "uninstall: files outside stay" "$(exists "$root/outside") $(exists "$HOME/outside")" \
  "yes yes"
line "uninstall: says the settings stay" "$out" \
  "Vermilion was removed. Your settings stay in $XDG_CONFIG_HOME/vermilion."
if [ "$updates_mime" = yes ]; then
  expect "uninstall: the MIME cache no longer lists the entry" \
    "$(grep -c "$id" "$data/applications/mimeinfo.cache" 2>/dev/null)" 0
fi
if [ -n "$icon_tool" ]; then
  # With no icon left the tool keeps no cache at all; either way the icons are no longer in one.
  expect "uninstall: the icon cache no longer holds the icons" \
    "$(if [ -f "$icon_cache" ]; then grep -ca "$id" "$icon_cache"; else printf 0; fi)" 0
fi

# 6. A second --uninstall: nothing is installed.
run "$folder/install.sh" --uninstall
expect "second uninstall: status" "$status" 1
line "second uninstall: why" "$out" "Vermilion is not installed here: $list is missing."

# 7. Programs that cannot run: a missing library (Enchant 2's too, LB-34), then a glibc that is
# too old. Nothing is installed. Each stand-in prints the loader's line from a here-document.
rm -f "$root/deb"
for missing in libgtksourceview-5.so.0:libgtksourceview-5-0 libenchant-2.so.2:libenchant-2-2; do
  library=${missing%%:*} package=${missing#*:}
  cp -a "$folder" "$root/$library" || exit 2
  loader="vermilion: error while loading shared libraries: $library: cannot open shared object"
  loader+=' file: No such file or directory'
  printf '#!/bin/sh\ncat >&2 <<"END"\n%s\nEND\nexit 127\n' "$loader" >"$root/$library/bin/vermilion"
  run "$root/$library/install.sh"
  expect "$library: nothing" "$status $(exists "$bin/vermilion") $(exists "$list")" "1 no no"
  expect "$library: the lines" "$out" "Vermilion cannot run on this system:
  missing: $library (package $package)
  sudo apt install $package
Nothing was installed."
done
cp -a "$folder" "$root/glibc" || exit 2
loader="vermilion: /lib/x86_64-linux-gnu/libc.so.6: version \`GLIBC_2.99' not found"
loader+=' (required by vermilion)'
printf '#!/bin/sh\ncat >&2 <<"END"\n%s\nEND\nexit 1\n' "$loader" >"$root/glibc/bin/vermilion"
run "$root/glibc/install.sh"
expect "old glibc: status" "$status" 1
expect "old glibc: the lines" "$out" "Vermilion cannot run on this system:
  glibc 2.99 or newer is needed (Ubuntu 24.04 or later has it)
Nothing was installed."
expect "old glibc: no file" "$(exists "$bin/vermilion") $(exists "$list")" "no no"

# 8. The options.
run "$folder/install.sh" --help
expect "--help: status" "$status" 0
expect "--help: the first line" "$(head -n 1 <<<"$out")" \
  "usage: install.sh [--make-default | --uninstall | --help]"
run "$folder/install.sh" --no-such-option
expect "an unknown option: status" "$status" 2
run "$folder/install.sh" --make-default --uninstall
expect "two options: status" "$status" 2
expect "the options installed nothing" "$(exists "$bin/vermilion")" no

if [ "$fail" -eq 0 ]; then
  printf 'install script check: clean\n'
  exit 0
fi
printf 'install script check: DIRTY\n'
exit 1
