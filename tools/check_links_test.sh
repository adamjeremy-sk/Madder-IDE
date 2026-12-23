#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Tests tools/check_links.sh on small programs of its own, built with and without link-time
# optimisation: what it finds in each, and what it says it cannot check.
set -u -o pipefail

# Usage: check_links_test.sh SCRIPT COMPILER
# Builds a library of one function and programs that hold it or not in a temporary folder with
# COMPILER (a C++ compiler), and runs SCRIPT on them. Every output but its line "needs: " is
# compared whole, with the exit code as its last line. Exits 77 (a skip for ctest) where nm,
# readelf or ar is not installed, or where COMPILER is not GCC with its link-time optimisation.

if [ "$#" -ne 2 ]; then
  printf 'usage: check_links_test.sh SCRIPT COMPILER\n'
  exit 2
fi
script=$1
compiler=$2
for tool in ar nm readelf; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    printf 'SKIP %s not installed\n' "$tool"
    exit 77
  fi
done
root=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-links.XXXXXX") || exit 2
trap 'rm -rf "$root"' EXIT

printf 'int secret_part(int x) { return x * 3; }\n' >"$root/part.cpp"
printf 'int secret_part(int);\nint main(int c, char**) { return secret_part(c); }\n' \
  >"$root/holds.cpp"
printf 'int main(int c, char**) { return c; }\n' >"$root/bare.cpp"

# Builds the library and the two programs into the folder $1 with the flags that follow it.
build() {
  local dir="$root/$1"
  shift
  mkdir -p "$dir" &&
    "$compiler" -O2 "$@" -c "$root/part.cpp" -o "$dir/part.o" &&
    ar rcs "$dir/libpart.a" "$dir/part.o" &&
    "$compiler" -O2 "$@" "$root/holds.cpp" "$dir/libpart.a" -o "$dir/holds" &&
    "$compiler" -O2 "$@" "$root/bare.cpp" -o "$dir/bare"
}

build plain || exit 2
lto_sections=0
if build lto -flto -ffat-lto-objects 2>/dev/null; then
  lto_sections=$(readelf -SW "$root/lto/libpart.a" | grep -c '[.]gnu[.]lto_')
fi
if [ "$lto_sections" -eq 0 ]; then
  printf "SKIP no link-time optimisation of GCC's kind in %s\n" "$compiler"
  exit 77
fi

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

# Runs the script with the given arguments and prints its output without the line of the libraries
# the program needs, which depend on the system, then "exit=" and its code.
run() {
  local out code
  out=$("$script" "$@" 2>&1)
  code=$?
  printf '%s\n' "$out" | grep -v '^needs: '
  printf 'exit=%d' "$code"
}

expect 'a function of the library is found in an ordinary program' \
  "$(run "$root/plain/holds" "$root/plain/libpart.a")" \
  'FOREIGN-SYMBOL libpart.a _Z11secret_parti
libpart.a: strong symbols 1, in the program 1
link check: DIRTY
exit=1'

expect 'an ordinary program without it is clean' \
  "$(run "$root/plain/bare" "$root/plain/libpart.a")" \
  'libpart.a: strong symbols 1, in the program 0
link check: clean
exit=0'

expect 'link-time optimisation hides the function, and the script says so' \
  "$(run "$root/lto/holds" "$root/lto/libpart.a")" \
  'libpart.a: built with link-time optimisation, its symbols are not checked
link check: clean (the libraries it needs; symbols not checked: 1)
exit=0'

expect 'a function found all the same is still a finding' \
  "$(run "$root/plain/holds" "$root/lto/libpart.a")" \
  'FOREIGN-SYMBOL libpart.a _Z11secret_parti
libpart.a: strong symbols 1, in the program 1
link check: DIRTY
exit=1'

expect 'each library is judged by itself' \
  "$(run "$root/plain/bare" "$root/lto/libpart.a" "$root/plain/libpart.a")" \
  'libpart.a: built with link-time optimisation, its symbols are not checked
libpart.a: strong symbols 1, in the program 0
link check: clean (the libraries it needs; symbols not checked: 1)
exit=0'

# A library of the forbidden names, empty, for a program to need.
mkdir -p "$root/so" &&
  "$compiler" -shared -fPIC -Wl,-soname,libexpat.so.1 "$root/part.cpp" -o "$root/so/libexpat.so.1" &&
  "$compiler" -O2 -flto -Wl,--no-as-needed "$root/bare.cpp" "$root/so/libexpat.so.1" \
    -o "$root/lto/needs" || exit 2
expect 'a forbidden library is found with link-time optimisation too' \
  "$(run "$root/lto/needs" "$root/lto/libpart.a")" \
  'FORBIDDEN-LIBRARY libexpat.so.1
libpart.a: built with link-time optimisation, its symbols are not checked
link check: DIRTY
exit=1'

# Enchant 2, which both programs link for spell checking (LB-34), is allowed.
"$compiler" -shared -fPIC -Wl,-soname,libenchant-2.so.2 "$root/part.cpp" \
  -o "$root/so/libenchant-2.so.2" &&
  "$compiler" -O2 -Wl,--no-as-needed "$root/bare.cpp" "$root/so/libenchant-2.so.2" \
    -o "$root/plain/speller" || exit 2
expect 'Enchant 2 is allowed' \
  "$(run "$root/plain/speller" "$root/plain/libpart.a")" \
  'libpart.a: strong symbols 1, in the program 0
link check: clean
exit=0'

# With --no-gui, expat is allowed and the GUI's libraries are not.
"$compiler" -shared -fPIC -Wl,-soname,libgtk-4.so.1 "$root/part.cpp" -o "$root/so/libgtk-4.so.1" &&
  "$compiler" -O2 -Wl,--no-as-needed "$root/bare.cpp" "$root/so/libgtk-4.so.1" \
    -o "$root/plain/needs-gtk" || exit 2
expect 'with --no-gui, expat is allowed' \
  "$(run --no-gui "$root/lto/needs")" \
  'link check: clean
exit=0'
expect 'with --no-gui, GTK is not' \
  "$(run --no-gui "$root/plain/needs-gtk")" \
  'FORBIDDEN-LIBRARY libgtk-4.so.1
link check: DIRTY
exit=1'

if [ "$fail" -eq 0 ]; then
  printf 'check_links: every check passed\n'
fi
exit "$fail"
