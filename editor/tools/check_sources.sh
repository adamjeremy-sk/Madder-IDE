#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks each source file's header (SPDX line, copyright lines, purpose comment) and its size.
set -u -o pipefail
export LC_ALL=C

# REUSE-IgnoreStart
# Usage: check_sources.sh [FILE...]
# With no files it checks every .cpp, .h and .sh file under src, tests and tools. The header
# rule, after an optional #! line and in the file's comment mark (# for .sh, // for the rest):
# the SPDX line, then Adam's copyright line, then up to four more copyright lines in the form
# Copyright (C) <year> <name> (@<handle>), then the docs/AUTHORS.md line only after the fifth, then
# the purpose comment. Exit: 0; 1 for a bad header, a missing purpose comment or a file over its
# limit; 2 for a missing file.

if [ "$#" -eq 0 ]; then
  cd "$(dirname "$0")/.." || exit 2
  list=$(find src tests tools -type f \( -name '*.cpp' -o -name '*.h' -o -name '*.sh' \) | LC_ALL=C sort)
else
  list=$(printf '%s\n' "$@")
fi

# Checks the header of $1 and prints its one message when the rule fails. The rule, in order:
# the SPDX line; Adam's line; up to four more copyright lines; the docs/AUTHORS.md line, only after
# the fifth; then the purpose comment.
check_header() {
  local f=$1
  local mark
  case "$f" in
  *.sh) mark='#' ;;
  *) mark='//' ;;
  esac
  local -a head=()
  mapfile -t -n 9 head <"$f"
  local spdx="$mark SPDX-License-Identifier: GPL-3.0-or-later"
  local adam="^$mark Copyright \\(C\\) [0-9]{4} Adam Hainstock \\(@adamjeremy-sk\\)\$"
  local other="^$mark Copyright \\(C\\) [0-9]{4} [^ ()@]([^()@]*[^ ()@])? \\(@[A-Za-z0-9]+(-[A-Za-z0-9]+)*\\)\$"
  local further="$mark Further copyright holders: see docs/AUTHORS.md"
  local purpose="^$mark [^ ]"
  local line n=1
  line=${head[0]-}
  if [ "${line:0:2}" = '#!' ]; then
    n=2
  fi
  line=${head[n - 1]-}
  if [ "$line" != "$spdx" ]; then
    printf 'BAD-HEADER %s:%d: expected the SPDX line\n' "$f" "$n"
    return
  fi
  n=$((n + 1))
  line=${head[n - 1]-}
  if [[ ! $line =~ $adam ]]; then
    printf 'BAD-HEADER %s:%d: expected the copyright line of Adam Hainstock\n' "$f" "$n"
    return
  fi
  local copyrights=1
  while :; do
    n=$((n + 1))
    line=${head[n - 1]-}
    if [[ $line =~ $other ]]; then
      copyrights=$((copyrights + 1))
      if [ "$copyrights" -gt 5 ]; then
        printf 'BAD-HEADER %s:%d: more than five copyright lines (list the others in docs/AUTHORS.md)\n' "$f" "$n"
        return
      fi
      continue
    fi
    break
  done
  if [ "$line" = "$further" ]; then
    if [ "$copyrights" -lt 5 ]; then
      printf 'BAD-HEADER %s:%d: the docs/AUTHORS.md line before the fifth copyright line\n' "$f" "$n"
      return
    fi
    n=$((n + 1))
    line=${head[n - 1]-}
  fi
  if [[ $line =~ $other ]]; then
    printf 'BAD-HEADER %s:%d: more than five copyright lines (list the others in docs/AUTHORS.md)\n' "$f" "$n"
    return
  fi
  case "$line" in
  "$mark Copyright"*)
    printf 'BAD-HEADER %s:%d: copyright line not in the form Copyright (C) <year> <name> (@<handle>)\n' "$f" "$n"
    return ;;
  "$mark SPDX-"* | "$mark Further copyright holders"*)
    printf 'BAD-HEADER %s:%d: a header line in place of the purpose comment\n' "$f" "$n"
    return ;;
  esac
  if [[ ! $line =~ $purpose ]]; then
    printf 'MISSING-PURPOSE %s:%d\n' "$f" "$n"
  fi
}
# REUSE-IgnoreEnd

checked=0
bad_header=0
missing_purpose=0
review=0
fail=0
missing_file=0

while IFS= read -r f; do
  [ -n "$f" ] || continue
  checked=$((checked + 1))
  if [ ! -r "$f" ]; then
    printf 'MISSING-FILE %s\n' "$f"
    missing_file=$((missing_file + 1))
    continue
  fi
  lines=$(awk 'END {print NR}' "$f")
  case "$f" in
  tests/*) review_limit=500 fail_limit=800 ;;
  *) review_limit=300 fail_limit=500 ;;
  esac
  if [ "$lines" -gt "$fail_limit" ]; then
    status=FAIL
    fail=$((fail + 1))
  elif [ "$lines" -gt "$review_limit" ]; then
    status=REVIEW
    review=$((review + 1))
  else
    status=OK
  fi
  printf '%-6s %5d %s\n' "$status" "$lines" "$f"
  msg=$(check_header "$f")
  if [ -n "$msg" ]; then
    printf '%s\n' "$msg"
    case "$msg" in
    BAD-HEADER*) bad_header=$((bad_header + 1)) ;;
    MISSING-PURPOSE*) missing_purpose=$((missing_purpose + 1)) ;;
    esac
  fi
done < <(printf '%s\n' "$list")

printf 'checked %d files: %d bad header, %d missing purpose, %d review, %d fail, %d missing file\n' \
  "$checked" "$bad_header" "$missing_purpose" "$review" "$fail" "$missing_file"

if [ "$missing_file" -gt 0 ]; then
  exit 2
elif [ "$bad_header" -gt 0 ] || [ "$missing_purpose" -gt 0 ] || [ "$fail" -gt 0 ]; then
  exit 1
else
  exit 0
fi
