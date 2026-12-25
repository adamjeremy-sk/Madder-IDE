#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Tests tools/check_sources.sh on made-up files: their headers, purpose comments and sizes.
set -u -o pipefail

# Usage: check_sources_test.sh SCRIPT
# Writes small files into a temporary folder and runs SCRIPT on them from there, one case at a
# time. Every output is compared whole, with the exit code as its last line.

if [ "$#" -ne 1 ]; then
  printf 'usage: check_sources_test.sh SCRIPT\n'
  exit 2
fi
script="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
if [ ! -x "$script" ]; then
  printf 'not a program: %s\n' "$1"
  exit 2
fi
root=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-sources.XXXXXX") || exit 2
trap 'rm -rf "$root"' EXIT
cd "$root" && mkdir tests || exit 2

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

# Writes the file $1 with one line for each further argument.
put() {
  local f=$1
  shift
  printf '%s\n' "$@" >"$f"
}

# Writes the file $1 with a right header and $2 lines in all.
fill() {
  local i
  {
    printf '%s\n' "$spdx" "$adam" "$purpose"
    for ((i = 4; i <= $2; i++)); do
      printf 'int x%d;\n' "$i"
    done
  } >"$1"
}

# Runs the script on the given files and prints its output, then "exit=" and its code.
run() {
  local out code
  out=$("$script" "$@" 2>&1)
  code=$?
  printf '%s\nexit=%s' "$out" "$code"
}

# The status line of the file $3 of $2 lines with status $1.
row() {
  printf '%-6s %5d %s\n' "$1" "$2" "$3"
}

# What the script prints for the one file $1 of $2 lines: its status line (OK), the line $3 when
# not empty, the summary with $4 bad headers and $5 missing purposes, and the exit code $6.
one() {
  row OK "$2" "$1"
  if [ -n "$3" ]; then
    printf '%s\n' "$3"
  fi
  printf 'checked 1 files: %d bad header, %d missing purpose, 0 review, 0 fail, 0 missing file' \
    "$4" "$5"
  printf '\nexit=%d' "$6"
}

# Checks that the file $1 of $2 lines passes; $3 names the check.
good() {
  expect "$3" "$(run "$1")" "$(one "$1" "$2" '' 0 0 0)"
}

# Checks that the file $1 of $2 lines has a bad header at line $3 for the reason $4; $5 names it.
bad() {
  expect "$5" "$(run "$1")" "$(one "$1" "$2" "BAD-HEADER $1:$3: $4" 1 0 1)"
}

# Checks that the file $1 of $2 lines lacks its purpose comment at line $3; $4 names the check.
nopurpose() {
  expect "$4" "$(run "$1")" "$(one "$1" "$2" "MISSING-PURPOSE $1:$3" 0 1 1)"
}

# REUSE-IgnoreStart
spdx='// SPDX-License-Identifier: GPL-3.0-or-later'
adam='// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)'
purpose='// Says what the file is for.'
c1="// Copyright (C) 2027 Ann-Marie O'Neil Jr. (@ann-2)"
c2="// Copyright (C) 2027 $(printf 'Jos\303\251 N\303\272\303\261ez') (@jnunez)"
c3='// Copyright (C) 2028 Bo Li (@bo-li-7)'
c4='// Copyright (C) 2029 Q (@q)'
c5='// Copyright (C) 2030 Dana Example (@DanaX)'
further='// Further copyright holders: see docs/AUTHORS.md'
no_spdx='expected the SPDX line'
no_adam='expected the copyright line of Adam Hainstock'
form='copyright line not in the form Copyright (C) <year> <name> (@<handle>)'
too_many='more than five copyright lines (list the others in docs/AUTHORS.md)'
early='the docs/AUTHORS.md line before the fifth copyright line'
misplaced='a header line in place of the purpose comment'

put ok.cpp "$spdx" "$adam" "$purpose" 'int x;'
good ok.cpp 4 'the header of Adam alone'
put ok.sh '#!/usr/bin/env bash' '# SPDX-License-Identifier: GPL-3.0-or-later' "${adam/\/\//#}" \
  '# Says what the script is for.' 'exit 0'
good ok.sh 5 'a script with a #! line'
put plain.sh '# SPDX-License-Identifier: GPL-3.0-or-later' "${adam/\/\//#}" '# Says what.'
good plain.sh 3 'a script without a #! line'
put ok.h "$spdx" "$adam" "$c2" "$purpose"
good ok.h 4 'a name in letters beyond ASCII'
put five.cpp "$spdx" "$adam" "$c1" "$c2" "$c3" "$c4" "$purpose"
good five.cpp 7 'five copyright lines'
put further.cpp "$spdx" "$adam" "$c1" "$c2" "$c3" "$c4" "$further" "$purpose"
good further.cpp 8 'the docs/AUTHORS.md line after the fifth'
put full.sh '#!/bin/sh' '# SPDX-License-Identifier: GPL-3.0-or-later' "${adam/\/\//#}" \
  "${c1/\/\//#}" "${c2/\/\//#}" "${c3/\/\//#}" "${c4/\/\//#}" "${further/\/\//#}" '# Says what.'
good full.sh 9 'the longest header, nine lines'

put nospdx.cpp "$adam" "$purpose"
bad nospdx.cpp 2 1 "$no_spdx" 'no SPDX line'
put mit.cpp '// SPDX-License-Identifier: MIT' "$adam" "$purpose"
bad mit.cpp 3 1 "$no_spdx" 'another licence'
put mark.cpp '# SPDX-License-Identifier: GPL-3.0-or-later' "${adam/\/\//#}" '# Says what.'
bad mark.cpp 3 1 "$no_spdx" 'a .cpp file with the comment mark of a script'
put mark.sh '#!/usr/bin/env bash' "$spdx" "$adam" "$purpose"
bad mark.sh 4 2 "$no_spdx" 'a script with the comment mark of C++'
put space.cpp "$spdx " "$adam" "$purpose"
bad space.cpp 3 1 "$no_spdx" 'an SPDX line with a space at its end'
put crlf.cpp "$spdx"$'\r' "$adam" "$purpose"
bad crlf.cpp 3 1 "$no_spdx" 'an SPDX line that ends in a carriage return'
: >empty.cpp
bad empty.cpp 0 1 "$no_spdx" 'an empty file'
put late.cpp '// A comment first.' "$spdx" "$adam" "$purpose"
bad late.cpp 4 1 "$no_spdx" 'an SPDX line that is not the first'
put first.cpp "$spdx" "$c1" "$adam" "$purpose"
bad first.cpp 4 2 "$no_adam" 'a contributor before Adam'
for line in '// Copyright (C) 2026-2027 Adam Hainstock (@adamjeremy-sk)' "$adam " \
  '// Copyright (C) 26 Adam Hainstock (@adamjeremy-sk)' '// Copyright (C) 2026 Adam Hainstock' \
  '// copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)'; do
  put adam.cpp "$spdx" "$line" "$purpose"
  bad adam.cpp 3 2 "$no_adam" "the line of Adam as: $line"
done
put alone.cpp "$spdx"
bad alone.cpp 1 2 "$no_adam" 'the SPDX line alone'

for line in '// Copyright (C) 2027 Bob Example' '// Copyright (C) 2027 Bob Example (bob)' \
  '// Copyright (c) 2027 Bob Example (@bob)' '// Copyright (C) 27 Bob Example (@bob)' \
  '// Copyright (C) 2027-2028 Bob Example (@bob)' '// Copyright (C) 2027 Bob Example (@bob_x)' \
  '// Copyright (C) 2027 Bob Example (@bob-)' '// Copyright (C) 2027 Bob Example (@a--b)' \
  '// Copyright (C) 2027 Bob Example <bob@example.org>' '// Copyright (C) 2027 (@bob)' \
  '// Copyright (C) 2027  Bob Example (@bob)' '// Copyright (C) 2027 Bob Example  (@bob)' \
  "$c1 " '// Copyright: Bob Example (@bob)' '// Copyright (C) 2027 bob@example.org (@bob)'; do
  put form.cpp "$spdx" "$adam" "$line" "$purpose"
  bad form.cpp 4 3 "$form" "not in the form: $line"
done
put middle.cpp "$spdx" "$adam" "$c1" '// Copyright (C) 2027 Bob Example' "$c2" "$purpose"
bad middle.cpp 6 4 "$form" 'a wrong line between right ones'

put six.cpp "$spdx" "$adam" "$c1" "$c2" "$c3" "$c4" "$c5" "$purpose"
bad six.cpp 8 7 "$too_many" 'six copyright lines'
put after.cpp "$spdx" "$adam" "$c1" "$c2" "$c3" "$c4" "$further" "$c5" "$purpose"
bad after.cpp 9 8 "$too_many" 'a copyright line after the docs/AUTHORS.md line'
put six.sh '#!/bin/sh' '# SPDX-License-Identifier: GPL-3.0-or-later' "${adam/\/\//#}" \
  "${c1/\/\//#}" "${c2/\/\//#}" "${c3/\/\//#}" "${c4/\/\//#}" "${c5/\/\//#}" '# Says what.'
bad six.sh 9 8 "$too_many" 'six copyright lines after a #! line'
put early.cpp "$spdx" "$adam" "$c1" "$c2" "$c3" "$further" "$purpose"
bad early.cpp 7 6 "$early" 'the docs/AUTHORS.md line after four copyright lines'
put earliest.cpp "$spdx" "$adam" "$further" "$purpose"
bad earliest.cpp 4 3 "$early" 'the docs/AUTHORS.md line right after Adam'
put reuse.cpp "$spdx" "$adam" '// SPDX-FileCopyrightText: 2027 Bob Example (@bob)' "$purpose"
bad reuse.cpp 4 3 "$misplaced" 'a REUSE copyright line in a source file'
put spdx2.cpp "$spdx" "$adam" "$spdx" "$purpose"
bad spdx2.cpp 4 3 "$misplaced" 'a second SPDX line'
put authors.cpp "$spdx" "$adam" "$c1" "$c2" "$c3" "$c4" \
  '// Further copyright holders: see AUTHORS' "$purpose"
bad authors.cpp 8 7 "$misplaced" 'an docs/AUTHORS.md line in other words'
put twice.cpp "$spdx" "$adam" "$c1" "$c2" "$c3" "$c4" "$further" "$further" "$purpose"
bad twice.cpp 9 8 "$misplaced" 'the docs/AUTHORS.md line twice'

put code.cpp "$spdx" "$adam" '#include <string>'
nopurpose code.cpp 3 3 'code right after the header'
put indent.cpp "$spdx" "$adam" '//  Two spaces.'
nopurpose indent.cpp 3 3 'two spaces after the comment mark'
put bare.cpp "$spdx" "$adam" '//'
nopurpose bare.cpp 3 3 'an empty comment'
put blank.cpp "$spdx" "$adam" '' "$purpose"
nopurpose blank.cpp 4 3 'an empty line before the purpose comment'
put header.cpp "$spdx" "$adam"
nopurpose header.cpp 2 3 'the header alone'
put block.cpp "$spdx" "$adam" '/* Says what. */'
nopurpose block.cpp 3 3 'a block comment'
put markp.sh '# SPDX-License-Identifier: GPL-3.0-or-later' "${adam/\/\//#}" "$purpose"
nopurpose markp.sh 3 3 'a script with a purpose comment of C++'
# REUSE-IgnoreEnd
put indent2.cpp "$spdx" "$adam" "  $c1" "$purpose"
nopurpose indent2.cpp 4 3 'a copyright line with spaces before its comment mark'
put lastp.cpp "$spdx" "$adam" "$c1" "$c2" "$c3" "$c4" "$further" 'int x;'
nopurpose lastp.cpp 8 8 'no purpose comment after the docs/AUTHORS.md line'

# Checks the one file $1 of $2 lines: its status $3, the review and fail counts $4 and $5 of the
# summary, and the exit code $6.
sized() {
  expect "$1 of $2 lines" "$(run "$1")" "$(row "$3" "$2" "$1"
    printf 'checked 1 files: 0 bad header, 0 missing purpose, %d review, %d fail, 0 missing file' \
      "$4" "$5"
    printf '\nexit=%d' "$6")"
}
fill l300.cpp 300
sized l300.cpp 300 OK 0 0 0
fill l301.cpp 301
sized l301.cpp 301 REVIEW 1 0 0
fill l500.cpp 500
sized l500.cpp 500 REVIEW 1 0 0
fill l501.cpp 501
sized l501.cpp 501 FAIL 0 1 1
fill tests/l501.cpp 501
sized tests/l501.cpp 501 REVIEW 1 0 0
fill tests/l800.cpp 800
sized tests/l800.cpp 800 REVIEW 1 0 0
fill tests/l801.cpp 801
sized tests/l801.cpp 801 FAIL 0 1 1
fill nolf.cpp 300
printf 'int last;' >>nolf.cpp
sized nolf.cpp 301 REVIEW 1 0 0

expect 'several files, in the order given' "$(run ok.cpp nospdx.cpp code.cpp l501.cpp l301.cpp)" \
  "$(row OK 4 ok.cpp
    row OK 2 nospdx.cpp
    printf 'BAD-HEADER nospdx.cpp:1: %s\n' "$no_spdx"
    row OK 3 code.cpp
    printf 'MISSING-PURPOSE code.cpp:3\n'
    row FAIL 501 l501.cpp
    row REVIEW 301 l301.cpp
    printf 'checked 5 files: 1 bad header, 1 missing purpose, 1 review, 1 fail, 0 missing file'
    printf '\nexit=1')"
expect 'a file that does not exist' "$(run ok.cpp nosuch.cpp)" \
  "$(row OK 4 ok.cpp
    printf 'MISSING-FILE nosuch.cpp\n'
    printf 'checked 2 files: 0 bad header, 0 missing purpose, 0 review, 0 fail, 1 missing file'
    printf '\nexit=2')"
expect 'a missing file before a bad header' "$(run nosuch.cpp nospdx.cpp)" \
  "$(printf 'MISSING-FILE nosuch.cpp\n'
    row OK 2 nospdx.cpp
    printf 'BAD-HEADER nospdx.cpp:1: %s\n' "$no_spdx"
    printf 'checked 2 files: 1 bad header, 0 missing purpose, 0 review, 0 fail, 1 missing file'
    printf '\nexit=2')"

exit "$fail"
