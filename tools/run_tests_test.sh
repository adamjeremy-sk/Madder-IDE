#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Tests tools/run_tests.sh on a small project of its own: which tests run after each kind of change,
# and which passes are never kept.
set -u -o pipefail

# Usage: run_tests_test.sh SCRIPT COMPILER
# Makes a project with two test programs, one of which reads a folder of the source tree, and two
# checks that are scripts, one of them known to SCRIPT with the files it reads; builds it with
# COMPILER (a C++ compiler) and runs SCRIPT after each change. Exits 77 (a skip for ctest) where
# COMPILER makes no program.

if [ "$#" -ne 2 ]; then
  printf 'usage: run_tests_test.sh SCRIPT COMPILER\n'
  exit 2
fi
# The sample is built with none of the caller's flags: a package build exports its own, and debug
# information (-g) names the source tree, so no program of the sample would ever be left out.
unset CFLAGS CXXFLAGS CPPFLAGS LDFLAGS CMAKE_BUILD_TYPE
root=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-run tests.XXXXXX") || exit 2
trap 'rm -rf "$root"' EXIT
project=$root/project
mkdir -p "$project/tools" "$project/data" || exit 2
cp "$1" "$project/tools/run_tests.sh" && chmod 755 "$project/tools/run_tests.sh" || exit 2
cat >"$project/CMakeLists.txt" <<'EOF'
cmake_minimum_required(VERSION 3.22)
project(sample LANGUAGES CXX)
enable_testing()
add_executable(reader reader.cpp)
target_compile_definitions(reader PRIVATE DATA_DIR="${CMAKE_SOURCE_DIR}/data")
add_executable(plain plain.cpp)
add_test(NAME Reader.First COMMAND reader first)
add_test(NAME Reader.Second COMMAND reader second)
add_test(NAME Plain.Only COMMAND plain)
set_tests_properties(Plain.Only PROPERTIES SKIP_RETURN_CODE 77)
add_test(NAME Script.Check COMMAND ${CMAKE_SOURCE_DIR}/check.sh)
add_test(NAME RunTests.Rules COMMAND ${CMAKE_SOURCE_DIR}/check.sh)
EOF
cat >"$project/reader.cpp" <<EOF
#include <fstream>
#include <string>
int main() {
    std::ifstream in(DATA_DIR "/word.txt");
    std::ifstream more("$project/more.txt");
    std::string word;
    in >> word;
    return word == "bad" ? 1 : 0;
}
EOF
printf 'int main() { return 0; }\n' >"$project/plain.cpp"
printf '#!/bin/sh\nexit 0\n' >"$project/check.sh" && chmod 755 "$project/check.sh"
printf 'good\n' >"$project/data/word.txt"
printf 'first\n' >"$project/tools/run_tests_test.sh"
fail=0

build() {
  cmake -S "$project" -B "$project/build" -DCMAKE_CXX_COMPILER="$compiler" >"$root/log" 2>&1 &&
    cmake --build "$project/build" >>"$root/log" 2>&1
}
compiler=$2
if ! build; then
  printf 'SKIP %s makes no program here\n' "$compiler"
  exit 77
fi

# Runs the script in the project's folder with the arguments after $3 and then those in `folder`: $1
# names the check, $2 is its exit code and $3 the tests that run, in their order.
folder=("$project/build")
runs() {
  local name=$1 code=$2 tests=$3 got
  shift 3
  (cd "$project" && tools/run_tests.sh "$@" "${folder[@]}") >"$root/out" 2>&1
  got="exit=$? $(sed -n 's/^ *[0-9]*\/[0-9]* Test *#\([0-9]*\): \([A-Za-z.]*\) .*/\1 \2/p' "$root/out" |
    sort -n | cut -d ' ' -f 2 | paste -sd ' ')"
  if [ "$got" = "exit=$code $tests" ]; then
    printf 'ok   %s\n' "$name"
  else
    printf 'FAIL %s\n--- got\n%s\n--- wanted\nexit=%s %s\n' "$name" "$got" "$code" "$tests"
    cat "$root/out"
    fail=1
  fi
}

every='Reader.First Reader.Second Plain.Only Script.Check RunTests.Rules'
runs 'the first run takes every test' 0 "$every"
runs 'nothing changed: only the script runs' 0 'Script.Check'
expected='run_tests: 5 tests in all, 1 run, 4 left out (unchanged since they passed)'
if [ "$(tail -n 1 "$root/out")" = "$expected" ]; then
  printf 'ok   the last line counts them\n'
else
  printf 'FAIL the last line: %s\n' "$(tail -n 1 "$root/out")"
  fail=1
fi
runs '--all takes every test' 0 "$every" --all
folder=()
runs 'no build folder named: it takes build/' 0 'Script.Check'
runs 'the same with --all' 0 "$every" --all
runs 'an option it does not know' 2 '' --none
folder=("$project/build")
printf 'second\n' >"$project/tools/run_tests_test.sh"
runs 'a check whose known file changed' 0 'Script.Check RunTests.Rules'

printf '// A comment.\nint main() { return 0; }\n' >"$project/plain.cpp" && build
runs 'a comment changes no byte of the program' 0 'Script.Check'
printf 'int main(int count, char**) { return count > 5; }\n' >"$project/plain.cpp" && build
runs 'a changed program runs, the other does not' 0 'Plain.Only Script.Check'

printf 'fine\n' >"$project/data/word.txt"
runs 'a changed file in a folder it reads' 0 'Reader.First Reader.Second Script.Check'
printf 'new\n' >"$project/data/another.txt"
runs 'a new file there' 0 'Reader.First Reader.Second Script.Check'
printf 'more\n' >"$project/more.txt"
runs 'a new file at a path the program holds' 0 'Reader.First Reader.Second Script.Check'
printf 'less\n' >"$project/more.txt"
runs 'a change of that file' 0 'Reader.First Reader.Second Script.Check'
rm "$project/more.txt"
runs 'the file gone' 0 'Reader.First Reader.Second Script.Check'
printf 'bad\n' >"$project/data/word.txt"
runs 'a failure is reported' 8 'Reader.First Reader.Second Script.Check'
runs 'and is never kept as a pass' 8 'Reader.First Reader.Second Script.Check'
printf 'fine\n' >"$project/data/word.txt"
runs 'nor is the older pass: it runs again' 0 'Reader.First Reader.Second Script.Check'

printf 'int main() { return 77; }\n' >"$project/plain.cpp" && build
runs 'a skipped test' 0 'Plain.Only Script.Check'
runs 'is never kept as a pass' 0 'Plain.Only Script.Check'
printf '#include <cstdio>\nint main() { std::puts("GLib-CRITICAL **: x"); }\n' \
  >"$project/plain.cpp" && build
runs 'a test that logs a critical line' 0 'Plain.Only Script.Check'
runs 'is never kept as a pass either' 0 'Plain.Only Script.Check'

printf 'int main() { return 0; }\n' >"$project/plain.cpp" && build
runs 'a clean pass again' 0 'Plain.Only Script.Check'
LANG=xx_XX.UTF-8 runs 'another language' 0 "$every"
sed -i 's/reader second/reader third/' "$project/CMakeLists.txt" && build
LANG=xx_XX.UTF-8 runs 'another way to start a test' 0 'Reader.First Reader.Second Script.Check'
# shellcheck disable=SC2016 # the variable is CMake's
sed -i 's/DATA_DIR="[^"]*"/DATA_DIR="${CMAKE_SOURCE_DIR}"/' "$project/CMakeLists.txt" && build
runs 'a program that names the whole source tree' 0 "$every"
runs 'runs every time' 0 'Reader.First Reader.Second Script.Check'

if [ "$("$project/tools/run_tests.sh" "$project/none" 2>&1)" != "run_tests: no build folder $project/none" ]; then
  printf 'FAIL a build folder that is not there\n'
  fail=1
fi
if [ "$fail" -eq 0 ]; then
  printf 'run_tests: every check passed\n'
fi
exit "$fail"
