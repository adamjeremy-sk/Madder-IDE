#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Installs Vermilion from its unpacked .tar.gz into ~/.local, or removes that install again.
set -u

bin_dir="$HOME/.local/bin"
data_dir="${XDG_DATA_HOME:-$HOME/.local/share}"
keep_dir="$data_dir/vermilion"
list="$keep_dir/installed-files"
settings_dir="${XDG_CONFIG_HOME:-$HOME/.config}/vermilion"
here=$(cd "$(dirname "$0")" && pwd -P) || exit 1

# Prints the usage text; its first line is fixed.
usage() {
  printf '%s\n' \
    'usage: install.sh [--make-default | --uninstall | --help]' \
    '' \
    'Installs from this unpacked .tar.gz folder into ~/.local without a password: it checks the' \
    'program runs, copies the files, refreshes the menu and icons, and asks about the default.' \
    '--make-default skips the question; --uninstall removes the install, the settings stay.'
}

# True when the path lies under bin_dir/ or data_dir/ and has no . or .. component.
ours() {
  local path=$1
  case $path in
    "$bin_dir"/*|"$data_dir"/*) ;;
    *) return 1 ;;
  esac
  case /$path/ in
    */../*|*/./*) return 1 ;;
  esac
  return 0
}

# The Ubuntu 24.04 package that provides the library; nothing when it is unknown.
package_for() {
  case $1 in
    libgtk-4.so.1) printf 'libgtk-4-1' ;;
    libgtksourceview-5.so.0) printf 'libgtksourceview-5-0' ;;
    libgraphene-1.0.so.0) printf 'libgraphene-1.0-0' ;;
    libenchant-2.so.2) printf 'libenchant-2-2' ;;
    libpango-1.0.so.0) printf 'libpango-1.0-0' ;;
    libglib-2.0.so.0|libgobject-2.0.so.0|libgio-2.0.so.0) printf 'libglib2.0-0t64' ;;
    'libstdc++.so.6') printf 'libstdc++6' ;;
  esac
}

# The missing libraries: the `=> not found` lines of ldd and the loader's own line, each once.
missing_libraries() {
  local output=$1
  {
    ldd "$here/bin/vermilion" 2>/dev/null | awk '$3 == "not" { print $1 }'
    printf '%s\n' "$output" | sed -n 's/.*error while loading shared libraries: \([^:]*\):.*/\1/p'
  } | LC_ALL=C sort -u
}

# The highest glibc version the output says is missing; nothing when there is none.
missing_glibc() {
  printf '%s\n' "$1" | sed -n 's/.*version `\(GLIBC_[0-9.]*\)'"'"' not found.*/\1/p' \
    | sed 's/^GLIBC_//' | sort -V | tail -n 1
}

# Keeps the version when the program runs; otherwise prints what is missing and returns 1.
check() {
  local output status
  output=$("$here/bin/vermilion" --version 2>&1)
  status=$?
  if [ "$status" -eq 0 ]; then
    case $output in
      "Vermilion Editor "*)
        version=${output#Vermilion Editor }
        return 0
        ;;
    esac
  fi
  printf 'Vermilion cannot run on this system:\n' >&2
  local libraries packages library package known
  libraries=$(missing_libraries "$output")
  packages=''
  known=no
  while IFS= read -r library; do
    [ -n "$library" ] || continue
    package=$(package_for "$library")
    if [ -n "$package" ]; then
      printf '  missing: %s (package %s)\n' "$library" "$package" >&2
      packages="$packages $package"
      known=yes
    else
      printf '  missing: %s\n' "$library" >&2
    fi
  done <<<"$libraries"
  glibc=$(missing_glibc "$output")
  if [ -n "$glibc" ]; then
    printf '  glibc %s or newer is needed (Ubuntu 24.04 or later has it)\n' "$glibc" >&2
  fi
  if [ "$known" = yes ]; then
    printf '  sudo apt install %s\n' \
      "$(printf '%s\n' $packages | LC_ALL=C sort -u | tr '\n' ' ' | sed 's/ $//')" >&2
  elif [ -z "$glibc" ]; then
    printf '%s\n' "$output" >&2
  fi
  printf 'Nothing was installed.\n' >&2
  return 1
}

# Copies the source to the destination through destination.new, with its mode, then renames it
# over the destination: a rename never fails with "Text file busy".
copy_file() {
  local source=$1 destination=$2
  mkdir -p "$(dirname "$destination")" || return 1
  cp "$source" "$destination.new" || return 1
  if [ -x "$source" ]; then
    chmod 755 "$destination.new" || return 1
  else
    chmod 644 "$destination.new" || return 1
  fi
  mv -f "$destination.new" "$destination"
}

# Copies every file under here/bin and here/share, and the script itself to keep_dir, and records
# the destination of each in the global `copied`, one absolute path per line.
copied=''
copy_files() {
  local source name
  copied=''
  for source in "$here"/bin/*; do
    [ -e "$source" ] || continue
    name=${source##*/}
    copy_file "$source" "$bin_dir/$name" || return 1
    copied="$copied$bin_dir/$name
"
  done
  while IFS= read -r source; do
    copy_file "$source" "$data_dir/${source#"$here/share/"}" || return 1
    copied="$copied$data_dir/${source#"$here/share/"}
"
  done < <(find "$here/share" -type f | LC_ALL=C sort)
  copy_file "$here/install.sh" "$keep_dir/install.sh" || return 1
  copied="$copied$keep_dir/install.sh
"
}

# Removes the old list's paths the new install did not write, but only the ones that are ours,
# and writes the new list through list.new.
write_list() {
  local old path
  old=''
  if [ -f "$list" ]; then
    old=$(cat "$list")
  fi
  if [ -n "$old" ]; then
    while IFS= read -r path; do
      [ -n "$path" ] || continue
      ours "$path" || continue
      if printf '%s\n' "$copied" | grep -Fxq -- "$path"; then
        continue
      fi
      rm -f "$path"
    done <<<"$old"
  fi
  printf '%s' "$copied" >"$list.new" || return 1
  mv -f "$list.new" "$list"
}

# Refreshes the menu's MIME cache and an existing icon cache; it never creates an icon cache.
refresh() {
  if command -v update-desktop-database >/dev/null 2>&1 && [ -d "$data_dir/applications" ]; then
    update-desktop-database -q "$data_dir/applications"
  fi
  local tool
  tool=$(command -v gtk-update-icon-cache || command -v gtk4-update-icon-cache)
  if [ -n "$tool" ] && [ -f "$data_dir/icons/hicolor/icon-theme.cache" ]; then
    "$tool" -q -t -f "$data_dir/icons/hicolor"
  fi
}

# The two warnings: a .deb install of Vermilion, and bin_dir missing from the PATH.
warn() {
  if [ "$(dpkg-query -W -f='${Status}' vermilion 2>/dev/null)" = 'install ok installed' ]; then
    printf '%s %s\n' \
      "warning: the package vermilion is also installed; remove one: sudo apt remove" \
      "vermilion, or $keep_dir/install.sh --uninstall" >&2
  fi
  case :$PATH: in
    *":$bin_dir:"*) ;;
    *)
      printf '%s %s\n' \
        "warning: $bin_dir is not on your PATH, so the menu hides Vermilion and the command" \
        "vermilion is not found; on Ubuntu, logging in again adds it." >&2
      ;;
  esac
}

# Makes Vermilion the default text editor; its own lines show, and a failure only warns.
make_default() {
  if ! PATH="$bin_dir:$PATH" "$bin_dir/vermilion" --make-default; then
    printf 'warning: vermilion --make-default failed; the install itself is complete.\n' >&2
  fi
  return 0
}

# Asks on a terminal whether Vermilion becomes the default; y is yes, anything else is no.
ask() {
  local answer
  printf 'Make Vermilion your default text editor? [y/N] '
  IFS= read -r answer || return 1
  case $answer in
    y|Y|yes|Yes|YES) return 0 ;;
  esac
  return 1
}

# Installs from here: the check, the files, the list, the refresh, the warnings, the question.
install() {
  if [ ! -x "$here/bin/vermilion" ] || [ ! -d "$here/share" ]; then
    printf '%s %s\n' \
      "install.sh runs only from the unpacked .tar.gz folder, which holds bin/vermilion;" \
      "to remove an install, run $keep_dir/install.sh --uninstall." >&2
    exit 1
  fi
  check || exit 1
  mkdir -p "$keep_dir" || exit 1
  copy_files || exit 1
  write_list || exit 1
  refresh
  warn
  if [ "$make_default_flag" = yes ]; then
    make_default
  elif [ -t 0 ]; then
    if ask; then
      make_default
    fi
  fi
  printf 'Vermilion %s is installed in %s/.local.\n' "$version" "$HOME"
  printf 'To remove it: %s/install.sh --uninstall\n' "$keep_dir"
}

# Removes the install: the defaults reverted, the list's files, the list and its folder.
uninstall() {
  local path
  if [ ! -f "$list" ]; then
    printf 'Vermilion is not installed here: %s is missing.\n' "$list" >&2
    exit 1
  fi
  if [ -x "$bin_dir/vermilion" ]; then
    if ! PATH="$bin_dir:$PATH" "$bin_dir/vermilion" --revert-default; then
      printf 'warning: vermilion --revert-default failed; check your default applications.\n' >&2
    fi
  fi
  while IFS= read -r path; do
    [ -n "$path" ] || continue
    ours "$path" || continue
    rm -f "$path"
  done < "$list"
  rm -f "$list"
  rmdir "$keep_dir" 2>/dev/null
  refresh
  printf 'Vermilion was removed. Your settings stay in %s.\n' "$settings_dir"
}

make_default_flag=no
if [ "$#" -eq 0 ]; then
  install
  exit $?
fi
if [ "$#" -ne 1 ]; then
  usage >&2
  exit 2
fi
case $1 in
  --make-default)
    make_default_flag=yes
    install
    exit $?
    ;;
  --uninstall)
    uninstall
    exit $?
    ;;
  --help|-h)
    usage
    exit 0
    ;;
  *)
    usage >&2
    exit 2
    ;;
esac
