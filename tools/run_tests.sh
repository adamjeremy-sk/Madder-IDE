#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Runs the tests that can have changed since they last passed, or every test with --all.
set -u -o pipefail

# Usage: tools/run_tests.sh [--all] [BUILD_DIR]        (BUILD_DIR: build)
# ctest knows every test; this script leaves out those whose result is known. A test program is
# left out when nothing it depends on has changed since all its tests passed, by a fingerprint of:
# - the program's bytes, which the linker leaves as they were when no code in it changed;
# - every file and folder of the source tree whose path is compiled into it, or given to its compiler
#   in a definition (the folders its tests read, the test's own sources);
# - its tests and how ctest starts them;
# - the system: the installed packages, the kernel, the user, the display and the language.
# A program that names the source tree itself is never left out. The checks that are scripts run
# every time, but for the slow ones that inputs_of() below knows. A test that failed, was skipped or
# logged a CRITICAL line leaves its program to run again. Passes are kept in BUILD_DIR/Testing/passed;
# --all runs everything and renews them. Before CI runs, run --all (Adam, 2026-12-15).
# VERMILION_TEST_JOBS is how many tests run at a time (12).
# Prints ctest's output, then one line that begins "run_tests: " with the counts. Exits as ctest
# does, or with 2 when it could not start.

# What a slow check reads, relative to the source tree: it runs only when one of these changed, in
# the tree or in the last commit (Release.Flow makes its releases from that).
inputs_of() {
  case "$1" in
  Release.Flow)
    printf '%s\n' tools debian website docs/CHANGELOG.md CMakeLists.txt src/apps/vermilion \
      .gitattributes
    ;;
  PpaUpload.DryRun)
    printf '%s\n' tools debian docs/CHANGELOG.md CMakeLists.txt .gitattributes
    ;;
  RunTests.Rules)
    printf '%s\n' tools/run_tests.sh tools/run_tests_test.sh
    ;;
  esac
}

jobs=${VERMILION_TEST_JOBS:-12}
all=0
if [ "${1-}" = --all ]; then
  all=1
  shift
fi
folder=${1:-build}
if [ "$#" -gt 1 ] || [ "$folder" != "${folder#-}" ]; then
  printf 'usage: run_tests.sh [--all] [BUILD_DIR]\n'
  exit 2
fi
source=$(cd "$(dirname "$0")/.." && pwd -P) || exit 2
build=$(cd "$folder" 2>/dev/null && pwd -P) || {
  printf 'run_tests: no build folder %s\n' "$folder"
  exit 2
}
passed=$build/Testing/passed
work=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-run-tests.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT
mkdir -p "$passed" || exit 2

# Every test: its number, its name and its program, and in defs how ctest starts it.
ctest --test-dir "$build" -N -V >"$work/listing" 2>&1 || {
  cat "$work/listing"
  exit 2
}
awk -v defs="$work/defs" '
  /^[0-9]+: / {
    text = $0
    sub(/^[0-9]+: /, "", text)
    if (text ~ /^Test command: /) {
      program = text
      sub(/^Test command: /, "", program)
      sub(/ ".*/, "", program)
      gsub(/\\ /, " ", program)
      held = ""
    }
    held = held text "\n"
    next
  }
  /^ *Test +#[0-9]+: / {
    number = $0
    sub(/^ *Test +#/, "", number)
    name = number
    sub(/:.*/, "", number)
    sub(/^[0-9]+: /, "", name)
    printf "%s\t%s\t%s\n", number, name, program
    printf "%s\t%s\n", program, name >defs
    count = split(held, lines, "\n")
    for (i = 1; i < count; ++i) printf "%s\t%s\n", program, lines[i] >defs
    program = held = ""
  }' "$work/listing" >"$work/tests"
total=$(grep -c '' "$work/tests")
if [ "$total" -eq 0 ]; then
  printf 'run_tests: no tests in %s\n' "$build"
  exit 2
fi

# What every fingerprint holds: the system and this script.
{
  if command -v dpkg-query >/dev/null 2>&1; then
    dpkg-query -W
  else
    cut -f 3 "$work/tests" | sort -u | while IFS= read -r file; do
      case "$file" in "$build"/*) ldd "$file" 2>/dev/null | awk '$3 ~ /^\// { print $3 }' ;; esac
    done | sort -u | while IFS= read -r file; do stat -L -c '%n %s %Y' "$file"; done
  fi
  uname -r
  id -u
  for name in DISPLAY WAYLAND_DISPLAY XDG_SESSION_TYPE XDG_CURRENT_DESKTOP GDK_BACKEND GTK_THEME \
    LANG LC_ALL TZ; do
    printf '%s=%s\n' "$name" "${!name-}"
  done
  sha256sum <"$0"
} >"$work/system"

# The sums of the files at a path of the source tree, or that nothing is there.
sums_of() {
  if [ -e "$1" ]; then
    find -L "$1" -type f -print0 | LC_ALL=C sort -z | xargs -0 -r sha256sum
  else
    printf 'missing %s\n' "$1"
  fi
}

# The programs in the build folder, their sums, and the paths of the source tree in each.
cut -f 3 "$work/tests" | sort -u | while IFS= read -r file; do
  case "$file" in "$build"/*) if [ -x "$file" ]; then printf '%s\n' "$file"; fi ;; esac
done >"$work/programs"
escaped=$(printf '%s' "$source" | sed 's/[][\.*^$+?(){}|]/\\&/g')
mkdir "$work/prints" "$work/paths"

# The definitions the compiler got for the program $1: Makefiles keep them in the program's own
# folder, Ninja in its one file. A path in them counts even where the compiler has split it up.
definitions_of() {
  local folder name
  folder=$(dirname "$1")
  name=$(basename "$1")
  if [ -f "$folder/CMakeFiles/$name.dir/flags.make" ]; then
    grep '_DEFINES = ' "$folder/CMakeFiles/$name.dir/flags.make"
  elif [ -f "$build/build.ninja" ]; then
    awk -v part="/CMakeFiles/$name.dir/" '
      /^build / { mine = index("/" $2, part) }
      mine && /^  DEFINES = / { print; exit }' "$build/build.ninja"
  fi
}

# The fingerprint of the program $1.
program_print() {
  local path key
  {
    cat "$work/system"
    sha256sum <"$1"
    awk -F '\t' -v program="$1" '$1 == program { sub(/^[^\t]*\t/, ""); print }' "$work/defs"
    { definitions_of "$1" && cat "$1"; } | grep -aoE "$escaped(/[A-Za-z0-9_.+/-]*)?" |
      LC_ALL=C sort -u | while IFS= read -r path; do
      if [ "${path%/}" = "$source" ]; then
        printf 'the source tree\n' && touch "$work/whole"
        continue
      fi
      key=$work/paths/$(printf '%s' "$path" | sha256sum | cut -c 1-32)
      [ -f "$key" ] || sums_of "$path" >"$key"
      cat "$key"
    done
  } | sha256sum | cut -d ' ' -f 1
}

# The fingerprint of the check $1, or nothing when its inputs are not known.
check_print() {
  local paths path
  paths=$(inputs_of "$1")
  [ -n "$paths" ] || return 0
  {
    cat "$work/system"
    while IFS= read -r path; do
      sums_of "$source/$path"
      git -C "$source" ls-tree HEAD -- "$path" 2>/dev/null
    done <<<"$paths"
  } | sha256sum | cut -d ' ' -f 1
}

# Which tests run: `unit` is a program, or a check by its name; a unit whose fingerprint is the one
# kept from its last pass is left out.
declare -A print_of leave_out
while IFS= read -r unit; do
  rm -f "$work/whole"
  print_of[$unit]=$(program_print "$unit")
  if [ -f "$work/whole" ]; then print_of[$unit]=; fi
done <"$work/programs"
record_of() { printf '%s/%s' "$passed" "$(printf '%s' "${1#"$build"/}" | tr '/ ' '%_')"; }
declare -A unit_of
while IFS=$'\t' read -r number name program; do
  unit=$program
  if [ -z "${print_of[$program]+known}" ]; then
    unit=check:$name
    print_of[$unit]=$(check_print "$name")
  fi
  unit_of[$name]=$unit
done <"$work/tests"
for unit in "${!print_of[@]}"; do
  record=$(record_of "$unit")
  if [ "$all" -eq 0 ] && [ -n "${print_of[$unit]}" ] && [ -f "$record" ] &&
    [ "$(cat "$record")" = "${print_of[$unit]}" ]; then
    leave_out[$unit]=1
  else
    rm -f "$record"
  fi
done

numbers=0,0,0
run=0
while IFS=$'\t' read -r number name program; do
  if [ -z "${leave_out[${unit_of[$name]}]+known}" ]; then
    numbers+=,$number
    run=$((run + 1))
  fi
done <"$work/tests"
code=0
if [ "$run" -gt 0 ]; then
  printf '%s\n' "$numbers" >"$work/numbers"
  ctest --test-dir "$build" --output-on-failure --timeout 120 -j "$jobs" -I "$work/numbers" 2>&1 |
    tee "$work/output"
  code=${PIPESTATUS[0]}
  # A unit is kept as passed when each of its tests passed and none logged a CRITICAL line.
  awk '/ Test +#[0-9]+: / && / Passed +[0-9.]+ sec/ {
         sub(/^.* Test +#[0-9]+: /, "")
         print $1
       }' "$work/output" | LC_ALL=C sort >"$work/good"
  awk '/^[0-9]+\/[0-9]+ Testing: / { name = $3 } /CRITICAL/ { print name }' \
    "$build/Testing/Temporary/LastTest.log" | LC_ALL=C sort -u >"$work/critical"
  declare -A good failed
  while IFS= read -r name; do good[$name]=1; done < <(LC_ALL=C comm -23 "$work/good" "$work/critical")
  for name in "${!unit_of[@]}"; do
    if [ -z "${good[$name]+known}" ]; then failed[${unit_of[$name]}]=1; fi
  done
  for unit in "${!print_of[@]}"; do
    if [ -n "${print_of[$unit]}" ] && [ -z "${leave_out[$unit]+known}" ] &&
      [ -z "${failed[$unit]+known}" ]; then
      printf '%s\n' "${print_of[$unit]}" >"$(record_of "$unit")"
    fi
  done
fi
printf 'run_tests: %d tests in all, %d run, %d left out (unchanged since they passed)\n' \
  "$total" "$run" "$((total - run))"
exit "$code"
