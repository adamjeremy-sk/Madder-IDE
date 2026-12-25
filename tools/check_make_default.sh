#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Runs a program's --make-default and --revert-default in a throw-away home with fake programs.
set -u -o pipefail

# The texts are compared with the English ones, whatever the language of the system.
export LC_ALL=C.UTF-8 LANGUAGE=

if [ "$#" -ne 2 ]; then
  printf 'usage: %s PROGRAM DESKTOP_ENTRY\n' "$0" >&2
  exit 2
fi
program=$1
entry=$2
own=$(basename "$entry")
root=$(mktemp -d) || exit 2
trap 'rm -rf "$root"' EXIT

# A home of its own: GIO reads and the program writes only here, with no display and the desktop
# "Test".
export HOME="$root/home" XDG_CONFIG_HOME="$root/config" XDG_DATA_HOME="$root/data"
export XDG_STATE_HOME="$root/state" XDG_CACHE_HOME="$root/cache" XDG_DATA_DIRS="$root/system"
export XDG_CONFIG_DIRS="$root/system-config" XDG_CURRENT_DESKTOP=Test GIO_USE_VFS=local
unset DISPLAY WAYLAND_DISPLAY
mkdir -p "$HOME" "$XDG_CONFIG_HOME" "$XDG_DATA_HOME/applications" "$XDG_STATE_HOME" \
  "$XDG_CACHE_HOME" "$XDG_DATA_DIRS" "$XDG_CONFIG_DIRS"
# GIO hides an entry whose program is not on the PATH.
PATH="$(dirname "$program"):$PATH"
cp "$entry" "$XDG_DATA_HOME/applications/$own"
for name in gedit mousepad; do
  printf '[Desktop Entry]\nType=Application\nName=%s\nExec=true %%F\nMimeType=text/plain;\n' \
    "$name" >"$XDG_DATA_HOME/applications/$name.desktop"
done
list="$XDG_CONFIG_HOME/mimeapps.list"
state="$XDG_STATE_HOME/vermilion/state.ini"
# The user's own choices for two types, and a desktop-specific one that wins for a third.
printf '[Default Applications]\ntext/plain=gedit.desktop\ntext/x-python=mousepad.desktop\n' >"$list"
printf '[Default Applications]\ntext/css=mousepad.desktop\n' >"$XDG_CONFIG_HOME/test-mimeapps.list"
# The user's file kept elsewhere behind a link, as dotfile managers keep it, and readable by the
# user alone: both options write through the link and keep the mode (LB-8).
mkdir "$root/dotfiles"
mv "$list" "$root/dotfiles/mimeapps.list"
chmod 600 "$root/dotfiles/mimeapps.list"
ln -s ../dotfiles/mimeapps.list "$list"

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

# Passes when $2 (what happened) begins with $3; $1 names the check.
expect_start() {
  case "$2" in
  "$3"*) printf 'ok   %s\n' "$1" ;;
  *)
    printf 'FAIL %s\n--- got\n%s\n--- wanted it to begin with\n%s\n' "$1" "$2" "$3"
    fail=1
    ;;
  esac
}

# Runs the program with the option $1: its standard output in `out` (exactly), its standard error
# in `err` and its exit status in `status`.
run() {
  out=$("$program" "$1" 2>"$root/err"; s=$?; printf x; exit "$s")
  status=$?
  out=${out%x}
  err=$(cat "$root/err")
}

run --make-default
expect "make-default: status" "$status" 0
expect "make-default: output" "$out" "Vermilion is the default for 32 of 33 types.
1 stays with another program (a desktop-specific setting wins).
A file manager that is already open may need a restart to see the change.
"
expect "make-default: no error" "$err" ""
expect "make-default: 33 defaults" "$(awk -F= -v id="$own" '$2 == id' "$list" | wc -l)" 33
expect "make-default: gedit recorded" \
  "$(grep -cF 'text/plain gedit.desktop\napplication/x-zerosize\n' "$state")" 1
expect "make-default: mousepad recorded" \
  "$(grep -cF 'text/x-python mousepad.desktop\ntext/x-python3\n' "$state")" 1
expect "make-default: 33 added" "$(grep -cF "=$own;" "$list")" 33
expect "make-default: the link stays" "$(readlink "$list")" "../dotfiles/mimeapps.list"
expect "make-default: the mode stays" "$(stat -c %a "$root/dotfiles/mimeapps.list")" 600
cp "$state" "$root/state-after-first"
cp "$list" "$root/list-after-first"

run --make-default
expect "second make-default: status" "$status" 0
expect "second make-default: output, nothing changed" "$out" \
  "Vermilion is the default for 32 of 33 types.
1 stays with another program (a desktop-specific setting wins).
"
expect "second make-default: the record stays" "$(cmp -s "$state" "$root/state-after-first"; echo $?)" 0
expect "second make-default: the list stays" "$(cmp -s "$list" "$root/list-after-first"; echo $?)" 0

run --revert-default
expect "revert-default: status" "$status" 0
expect "revert-default: output" "$out" "Your earlier programs are back for 2 types.
31 types use the system's default again.
A file manager that is already open may need a restart to see the change.
"
expect "revert-default: no error" "$err" ""
expect "revert-default: the editor is gone" "$(grep -cF "$own" "$list")" 0
expect "revert-default: gedit is back" "$(grep -cxF 'text/plain=gedit.desktop' "$list")" 1
expect "revert-default: mousepad is back" "$(grep -cxF 'text/x-python=mousepad.desktop' "$list")" 1
expect "revert-default: the record is empty" "$(grep -cx 'previous_defaults=' "$state")" 1
expect "revert-default: the link stays" "$(readlink "$list")" "../dotfiles/mimeapps.list"
expect "revert-default: the mode stays" "$(stat -c %a "$root/dotfiles/mimeapps.list")" 600

run --revert-default
expect "second revert-default: output" "$out" \
  "Vermilion was not your default for any of its types: nothing changed.
"

# A first run: no mimeapps.list yet.
rm "$list"
run --revert-default
expect "no mimeapps.list: revert-default changes nothing" "$status $out" "0 Vermilion was not your default for any of its types: nothing changed.
"
run --make-default
expect "no mimeapps.list: make-default" "$status $out" "0 Vermilion is the default for 32 of 33 types.
1 stays with another program (a desktop-specific setting wins).
A file manager that is already open may need a restart to see the change.
"

# A NUL byte in a comment: the revert keeps the rest of the file after it.
printf '# a note\0with a NUL byte\n[Mine]\nkeep=me\n' >>"$list"
run --revert-default
expect "NUL byte: revert-default status" "$status" 0
expect "NUL byte: the editor is gone" "$(grep -cF "$own" "$list")" 0
expect "NUL byte: the rest of the file stays" "$(grep -cx 'keep=me' "$list")" 1

# A mimeapps.list that cannot be read (a folder in its place).
mv "$list" "$root/list-saved"
mkdir "$list"
run --make-default
expect "unreadable mimeapps.list: make-default status" "$status" 1
expect_start "unreadable mimeapps.list: make-default error" "$err" "Could not read $list: "
run --revert-default
expect "unreadable mimeapps.list: revert-default status" "$status" 1
expect_start "unreadable mimeapps.list: revert-default error" "$err" "Could not read $list: "
rmdir "$list"
mv "$root/list-saved" "$list"

# A mimeapps.list that is not a key file: --make-default changes nothing (GIO replaced it).
cp "$list" "$root/list-saved"
cp "$state" "$root/state-saved"
printf 'not [ a key file\n' >"$list"
run --make-default
expect "not a key file: make-default status" "$status" 1
expect "not a key file: make-default error" "$err" \
  "Could not read $list: it is not a valid mimeapps.list"
expect "not a key file: nothing changed" \
  "$(cmp -s "$state" "$root/state-saved"; echo $?) $(cat "$list")" "0 not [ a key file"
cp "$root/list-saved" "$list"

# A state.ini that cannot be written (a file in place of its folder): nothing else changes.
rm -rf "$XDG_STATE_HOME/vermilion"
printf 'x' >"$XDG_STATE_HOME/vermilion"
cp "$list" "$root/list-before"
run --make-default
expect "unwritable state.ini: status" "$status" 1
expect_start "unwritable state.ini: error" "$err" "Could not record your earlier choices: "
expect "unwritable state.ini: mimeapps.list unchanged" \
  "$(cmp -s "$list" "$root/list-before"; echo $?)" 0
rm "$XDG_STATE_HOME/vermilion"

rm "$XDG_DATA_HOME/applications/$own"
run --make-default
expect "not installed: status" "$status" 1
expect "not installed: error" "$err" \
  "Vermilion is not installed: there is no $own in the applications folders."
expect "not installed: nothing changed" "$(cmp -s "$list" "$root/list-before"; echo $?)" 0

# No config folder at all: --make-default makes it, readable by the user alone, as GIO made it.
cp "$entry" "$XDG_DATA_HOME/applications/$own"
rm -rf "$XDG_CONFIG_HOME"
run --make-default
expect "no config folder: make-default" "$status $(grep -cF "=$own;" "$list")" "0 33"
expect "no config folder: its mode" "$(stat -c %a "$XDG_CONFIG_HOME")" 700

exit "$fail"
