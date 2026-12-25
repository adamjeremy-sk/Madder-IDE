#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Fills the website's download table with the exact sizes of a published release, and checks it.
set -u -o pipefail

# Usage: site_sizes.sh SITE_DIR
#        site_sizes.sh --names TAG SITE_DIR
# The release is the one the table names (data-release="vTAG" in SITE_DIR/download.html). Every
# element data-size-of="FILE" gets the size of that file of the release, and every element
# data-program-size-of="FILE.tar.gz" the size of the program bin/vermilion inside that archive, in
# place, in SITE_DIR's pages. It stops with a message, and changes nothing more, when:
#   - the pages name no release, or more than one;
#   - a download link of a page names another release, or a file the release does not hold;
#   - a page's status box does not lead to the news of that release, two status boxes differ, or
#     news.html has no item of that release;
#   - a size is left unfilled.
# A translated page (tools/site_languages.py) has a status box in its own words: that one only has to
# name the version, and its sizes are written the way its language writes them.
# --names checks only that the pages name the release TAG in all these places, before it exists:
# tools/release.sh runs it before a release starts, so a site not yet updated stops it there.
# The release's files come from GitHub through `gh` (GH_TOKEN set). For a test, SITE_SIZES_ASSETS
# names a file of "NAME SIZE" lines and SITE_SIZES_DOWNLOADS a folder holding the archives.

die() {
  printf 'site_sizes: %s\n' "$*" >&2
  exit 1
}

want=
if [ "${1-}" = --names ] && [ "$#" -eq 3 ]; then
  want=$2
  shift 2
fi
if [ "$#" -ne 1 ] || [ ! -f "$1/download.html" ]; then
  printf 'usage: site_sizes.sh [--names TAG] SITE_DIR (a folder holding download.html)\n' >&2
  exit 2
fi
site=$1
# Every page in the site's frame (its <main id="main"), the folders' too; the forwarding pages
# at the addresses of before the move (tools/site_docs.py, 2026-12-12) have none.
mapfile -t pages < <(grep -rl --include='*.html' '<main id="main"' "$site" | LC_ALL=C sort)
[ "${#pages[@]}" -gt 0 ] || die "$site holds no page"

# The release named by the table.
mapfile -t tags < <(grep -ho 'data-release="[^"]*"' "${pages[@]}" | sed 's/^data-release="//; s/"$//' | sort -u)
[ "${#tags[@]}" -eq 1 ] || die "the pages must name exactly one release (data-release), found ${#tags[@]}"
tag=${tags[0]}
case $tag in
  v[0-9]*) ;;
  *) die "the release '$tag' is not a version tag" ;;
esac
[ -z "$want" ] || [ "$tag" = "$want" ] || die "the website names the release $tag, not $want"

work=$(mktemp -d) || die "no temporary folder"
trap 'rm -rf "$work"' EXIT

# Every download link names this release.
while IFS= read -r link; do
  rest=${link#*/releases/download/}
  link_tag=${rest%%/*}
  [ "$link_tag" = "$tag" ] || die "a link names the release $link_tag, not $tag: $link"
done < <(grep -ho 'href="[^"]*/releases/download/[^"]*"' "${pages[@]}" | sed 's/^href="//; s/"$//' | sort -u)

# Every status box leads to the news of this release, all are the same, and the news has its item.
# A page in a folder reaches the site's root through ../, and 404.html, which answers at any
# address, through /, so each box is compared without that.
translated=()
for page in "${pages[@]}"; do
  rel=${page#"$site"/}
  box=$work/status.${rel//\//__}
  if ! grep -q '^<html lang="en"' "$page"; then
    translated+=("$page")
    awk '/<section class="box status"/,/<\/section>/' "$page" | grep -qF "${tag#v}" ||
      die "the status box of $rel does not name ${tag#v}"
    continue
  fi
  awk '/<section class="box status"/,/<\/section>/' "$page" |
    sed -E 's#(href|src)="(\.\./)+#\1="#g; s#(href|src)="/([^/])#\1="\2#g' >"$box"
  [ -s "$box" ] || die "$rel has no status box"
  grep -q "href=\"news.html#$tag\"" "$box" ||
    die "the status box of $rel does not lead to the news of $tag"
done
first=$(ls "$work"/status.* | head -n 1)
for box in "$work"/status.*; do
  cmp -s "$first" "$box" ||
    die "the status boxes of $(basename "$first" | cut -d. -f2- | sed 's#__#/#g') and $(basename "$box" | cut -d. -f2- | sed 's#__#/#g') differ"
done
grep -q "id=\"$tag\"" "$site/news.html" 2>/dev/null || die "news.html has no item of $tag (id=\"$tag\")"

if [ -n "$want" ]; then
  printf 'site_sizes: %s names the release %s\n' "$site" "$tag"
  exit 0
fi

# The release's files: "NAME SIZE" lines.
if [ -n "${SITE_SIZES_ASSETS:-}" ]; then
  cp "$SITE_SIZES_ASSETS" "$work/assets" || die "cannot read $SITE_SIZES_ASSETS"
else
  gh release view "$tag" --json assets --jq '.assets[] | "\(.name) \(.size)"' >"$work/assets" ||
    die "the release $tag cannot be read from GitHub (is it published?)"
fi
[ -s "$work/assets" ] || die "the release $tag holds no files"

size_of() {
  awk -v n="$1" '$1 == n { print $2; found = 1 } END { exit !found }' "$work/assets"
}

# 387128 -> "387 kB", 1307260 -> "1.3 MB", 290 -> "290 bytes" (decimal units, as Ubuntu shows them).
human() {
  awk -v b="$1" 'BEGIN {
    if (b < 1000) printf "%d bytes", b
    else if (b < 1000000) printf "%d kB", int(b / 1000 + 0.5)
    else printf "%.1f MB", b / 1000000
  }'
}

# Every download link names a file of the release.
while IFS= read -r link; do
  name=${link#*/releases/download/*/}
  size_of "$name" >/dev/null || die "the release $tag holds no file $name (linked from the site)"
done < <(grep -ho 'href="[^"]*/releases/download/[^"]*"' "${pages[@]}" | sed 's/^href="//; s/"$//' | sort -u)

# The sizes of the files.
regex_of() {
  printf '%s' "$1" | sed 's/[][\.*^$/|]/\\&/g'
}
while IFS= read -r name; do
  bytes=$(size_of "$name") || die "the release $tag holds no file $name (a size the table shows)"
  shown=$(human "$bytes")
  re=$(regex_of "$name")
  sed -i -E "s|(data-size-of=\"$re\"[^>]*>)[^<]*<|\\1$shown<|g" "${pages[@]}" || die "cannot write the pages"
done < <(grep -ho 'data-size-of="[^"]*"' "${pages[@]}" | sed 's/^data-size-of="//; s/"$//' | sort -u)

# The size of the program inside each archive the table names.
while IFS= read -r name; do
  size_of "$name" >/dev/null || die "the release $tag holds no file $name (a program size the table shows)"
  if [ -n "${SITE_SIZES_DOWNLOADS:-}" ]; then
    archive=$SITE_SIZES_DOWNLOADS/$name
  else
    gh release download "$tag" --pattern "$name" --dir "$work" || die "cannot download $name"
    archive=$work/$name
  fi
  bytes=$(tar -tvzf "$archive" | awk '$6 ~ /^[^\/]+\/bin\/vermilion$/ { print $3 }') ||
    die "cannot list $name"
  [ -n "$bytes" ] || die "$name holds no bin/vermilion"
  shown=$(human "$bytes")
  re=$(regex_of "$name")
  sed -i -E "s|(data-program-size-of=\"$re\"[^>]*>)[^<]*<|\\1$shown<|g" "${pages[@]}" ||
    die "cannot write the pages"
done < <(grep -ho 'data-program-size-of="[^"]*"' "${pages[@]}" | sed 's/^data-program-size-of="//; s/"$//' | sort -u)

# Every size element now holds a size and nothing else.
all=$(cat "${pages[@]}" | grep -o -E 'data-(program-)?size-of="' | wc -l)
done_=$(cat "${pages[@]}" | grep -o -E 'data-(program-)?size-of="[^"]*"[^>]*>[0-9][0-9.]* (bytes|kB|MB)<' | wc -l)
[ "$all" -eq "$done_" ] || die "$((all - done_)) of $all sizes are still unfilled"
if grep -Hn -E 'data-(program-)?size-of=.*&ndash;' "${pages[@]}" >&2; then
  die "a line with a size still holds a placeholder"
fi

# All six languages write a decimal comma; French and Russian have units of their own.
for page in ${translated[@]+"${translated[@]}"}; do
  units=()
  case $(sed -n 's/^<html lang="\([^"]*\)".*/\1/p' "$page") in
    fr) units=(-e '/size-of="/s/>([0-9,]+) MB</>\1 Mo</g; /size-of="/s/>([0-9]+) kB</>\1 ko</g'
      -e '/size-of="/s/>([0-9]+) bytes</>\1 octets</g') ;;
    ru) units=(-e '/size-of="/s/>([0-9,]+) MB</>\1 МБ</g; /size-of="/s/>([0-9]+) kB</>\1 кБ</g'
      -e '/size-of="/s/>([0-9]+) bytes</>\1 байт</g') ;;
    de) units=(-e '/size-of="/s/>([0-9]+) bytes</>\1 Byte</g') ;;
    id) units=(-e '/size-of="/s/>([0-9]+) bytes</>\1 byte</g') ;;
  esac
  sed -i -E -e '/size-of="/s/>([0-9]+)\.([0-9]+) MB</>\1,\2 MB</g' ${units[@]+"${units[@]}"} "$page" ||
    die "cannot write $page"
done
printf 'site_sizes: %s filled from the release %s\n' "$site" "$tag"
