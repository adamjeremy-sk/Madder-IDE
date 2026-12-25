#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Reads the PPA's state from Launchpad's public API: an upload accepted, a release's builds.
set -u -o pipefail

# Usage: launchpad_state.sh accepted SOURCE_VERSION...
#   Prints each SOURCE_VERSION (such as 0.1.3-1~ubuntu24.04.1) that the PPA does not hold yet,
#   pending or published; exits 0 when it holds them all and 1 when one is missing.
# Usage: launchpad_state.sh previous-builds VERSION
#   Prints the newest release in the PPA other than VERSION (its upstream version), then one line
#   "STATE<TAB>TITLE" for each of its builds; prints nothing when the PPA holds no other release.
# Both exit 2 when Launchpad does not answer. python3 reads the JSON of previous-builds.

api=https://api.launchpad.net/1.0/~adamjeremy-sk/+archive/ubuntu/vermilion
sources='ws.op=getPublishedSources&source_name=vermilion&exact_match=true'

usage() {
  printf 'usage: launchpad_state.sh accepted SOURCE_VERSION...\n'
  printf '       launchpad_state.sh previous-builds VERSION\n'
  exit 2
}
get() { curl -fsS --max-time 30 "$api?$1"; }

case "${1-}" in
accepted)
  shift
  [ "$#" -ge 1 ] || usage
  missing=0
  for source_version in "$@"; do
    count=$(get "$sources&ws.show=total_size&version=$source_version") || exit 2
    [[ "$count" =~ ^[0-9]+$ ]] || exit 2
    if [ "$count" -eq 0 ]; then
      printf '%s\n' "$source_version"
      missing=1
    fi
  done
  exit "$missing"
  ;;
previous-builds)
  [ "$#" -eq 2 ] || usage
  tmp=$(mktemp -d) || exit 2
  trap 'rm -rf "$tmp"' EXIT
  get "$sources&ws.size=30" >"$tmp/sources" &&
    get "ws.op=getBuildRecords&source_name=vermilion&ws.size=30" >"$tmp/builds" || exit 2
  python3 - "$2" "$tmp/sources" "$tmp/builds" <<'EOF' || exit 2
import json, sys

version, sources, builds = sys.argv[1:4]


def upstream(source_version):
    # "0.1.2-1~ubuntu24.04.1" -> "0.1.2": the Debian revision is after the last "-".
    return source_version.rsplit("-", 1)[0]


entries = json.load(open(sources))["entries"]
entries.sort(key=lambda e: e["date_created"], reverse=True)
previous = next((upstream(e["source_package_version"]) for e in entries
                 if e["status"] in ("Pending", "Published", "Superseded")
                 and upstream(e["source_package_version"]) != version), None)
if previous is not None:
    print(previous)
    for build in json.load(open(builds))["entries"]:
        if upstream(build["source_package_version"]) == previous:
            print(build["buildstate"] + "\t" + build["title"])
EOF
  ;;
*) usage ;;
esac
