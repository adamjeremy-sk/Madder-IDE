#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Cuts a release in one command: version, pull request, merge, signed tag, GitHub release, PPA, site.
set -u -o pipefail

# Usage: tools/release.sh [--dry-run] VERSION [DATE]
# Run on the gate branch, with a clean tree whose docs/CHANGELOG.md starts with the section
# "## VERSION (DATE)" (DATE is today when left out). It asks for the signing key's passphrase once,
# at the start, and keeps gpg-agent's cache alive while it waits, so nothing asks again. Each stage
# is written to evidence/<tag>/stages.done when it ends, and a second run after a failure skips
# the stages already done:
#   version  tools/release_version.sh, a build, the full test run, a signed-off commit, the push
#   pr       the pull request into main, and CI on it; its description is the changelog section,
#            then evidence/<tag>/pr-notes.md when that file is there (a longer account of the fixes)
#   merge    the merge commit made on GitHub, main pulled, the gate branch deleted on GitHub;
#            checked: its tree is the gate's, the version files pass their checks, no such tag yet
#   tag      the signed tag on the merge commit, pushed, and the Release workflow's run
#   draft    the draft's files: their sums, the source tarball equal to tools/source_tarball.sh's,
#            the .deb's version, the build attestations (GitHub's own gh, fetched when needed)
#   publish  SHA256SUMS.asc, the release published, its public files and signature checked
#   ppa      tools/ppa_upload.sh --dry-run, then the upload, its tarball the release's
#   accepted Launchpad holds every source package of the upload (it waits at most 15 minutes)
#   site     the Pages workflow run on main (website/, its sizes filled from this release), then the
#            live Download page, which must show this release with its sizes (at most 5 minutes)
# Before the first stage, and in a dry run, the PPA builds of the release before are checked: one
# that failed stops the run, unless VERMILION_ALLOW_FAILED_BUILDS=1 (for a release that fixes it).
# There too, website/ must name this release (tools/site_sizes.sh --names), and GitHub Pages must
# publish through GitHub Actions; each stops the run before anything changes.
# --dry-run checks the tools and the key, sets the version in a throw-away copy of HEAD and lists
# the stages left; it changes nothing. Logs: evidence/<tag>/release.log and times.txt.
# VERMILION_RELEASE_KEY names another signing key; VERMILION_RELEASE_KEEP, _POLL and _SOON, the
# seconds between the signatures that keep the passphrase cached (240), between Launchpad's and the
# website's checks (30), and between the looks for what GitHub shows soon after it is asked (10).

key=${VERMILION_RELEASE_KEY:-BD192105D1EA9F985672CA36270B03703093AFC7}
gh_version=2.106.1
# The SHA-256 of GitHub's gh_${gh_version}_linux_amd64.tar.gz, written here when the version was
# chosen (F13): the download is checked against it, not against a checksum file from the same
# place. A new gh_version needs a new sum.
gh_sha256=1bbab1a7006c882dcfb729ea48dd592958b0a681b38da26692018f941955266d
appstream=src/apps/vermilion/io.github.adamjeremy_sk.Vermilion.metainfo.xml
stages='version pr merge tag draft publish ppa accepted site'
keep=${VERMILION_RELEASE_KEEP:-240}
poll=${VERMILION_RELEASE_POLL:-30}
soon=${VERMILION_RELEASE_SOON:-10}

say() { printf '\n== %s %s\n' "$(date +%T)" "$*"; }
die() {
  printf 'STOPPED: %s\n' "$*"
  printf 'Run the same command again once it is fixed: the stages already done are skipped.\n'
  exit 1
}
need() { for tool in "$@"; do command -v "$tool" >/dev/null 2>&1 || die "MISSING $tool"; done; }
done_already() { grep -qx "$1" "$out/stages.done" 2>/dev/null; }

# The notes of the release: the first section of docs/CHANGELOG.md, without its heading.
notes() { awk '/^## /{n++; next} n==1' docs/CHANGELOG.md; }

stage_version() {
  local branch result
  branch=$(git branch --show-current)
  [[ "$branch" == gate/* ]] || die "not on a gate branch: '$branch'"
  # Only the version files may be changed already: by a run that stopped at its build or tests.
  if git status --porcelain | grep -v -x -E " M (CMakeLists.txt|debian/changelog|$appstream)" |
    grep -q .; then
    die "uncommitted changes besides the version files: commit the docs first"
  fi
  tools/check_translations.sh --complete || die "the translations are not complete"
  result=$(tools/release_version.sh "$root" "$version" "$date") || die "$result"
  printf '%s\n' "$result"
  if [ -n "$(git status --porcelain)" ]; then
    say "build and full test run ($out/build.txt, $out/ctest.txt)"
    { cmake -S . -B build && cmake --build build -j "$(nproc)"; } >"$out/build.txt" 2>&1 ||
      die "the build failed: $out/build.txt"
    ctest --test-dir build --output-on-failure --timeout 120 -j 12 >"$out/ctest.txt" 2>&1 ||
      die "a test failed: $out/ctest.txt"
    grep -E 'tests passed|tests failed' "$out/ctest.txt"
    if grep -qF '***Skipped' "$out/ctest.txt"; then
      die "a test was skipped: $out/ctest.txt"
    fi
    git add CMakeLists.txt debian/changelog "$appstream" || die "git add failed"
    git commit -s -m "Version $version" \
      -m "The version, the Debian and AppStream entries of $version, set by tools/release.sh." ||
      die "the commit failed"
  fi
  git push -u origin "$branch" || die "the push failed"
  printf '%s\n' "$branch" >"$out/branch"
}

stage_pr() {
  local branch try checks body
  branch=$(cat "$out/branch")
  if [ "$(gh pr view "$branch" --json state -q .state 2>/dev/null)" != OPEN ]; then
    body=$(notes)
    if [ -f "$out/pr-notes.md" ]; then
      body="$body"$'\n\n'"$(cat "$out/pr-notes.md")"
    fi
    gh pr create --base main --head "$branch" --title "Vermilion Editor $version" \
      --body "$body" || die "the pull request was not made"
  fi
  # CI's checks show up some seconds after the pull request.
  for try in $(seq 1 31); do
    [ "$try" -le 30 ] || die "no checks on the pull request after five minutes"
    checks=$(gh pr checks "$branch" 2>&1)
    grep -q 'no checks reported' <<<"$checks" || break
    sleep "$soon"
  done
  gh pr checks "$branch" --watch --interval 30
  gh pr checks "$branch" >/dev/null || die "CI did not pass: gh pr checks $branch"
}

stage_merge() {
  local branch merge rc
  branch=$(cat "$out/branch")
  if [ "$(gh pr view "$branch" --json state -q .state)" != MERGED ]; then
    gh pr merge "$branch" --merge --subject "Merge $branch: Vermilion Editor $version" \
      --body "Vermilion Editor $version; its notes are in docs/CHANGELOG.md." ||
      die "the merge failed"
  fi
  git switch main || die "main could not be checked out"
  git pull --ff-only || die "main could not be pulled"
  merge=$(git rev-parse HEAD)
  [ "$(git rev-parse "$merge^{tree}")" = "$(git rev-parse "$branch^{tree}")" ] ||
    die "the merge's tree differs from $branch's"
  [ "$(git rev-parse "$merge^2" 2>/dev/null)" = "$(git rev-parse "$branch")" ] ||
    die "main's newest commit is not the merge of $branch"
  if [ -n "$(git ls-remote --heads origin "$branch")" ]; then
    git push origin --delete "$branch" || die "the gate branch was not deleted on GitHub"
  fi
  tools/check_changelog.sh debian/changelog "$version" || die "debian/changelog"
  tools/check_changelog_md.sh docs/CHANGELOG.md debian/changelog "$appstream" "$version" ||
    die "docs/CHANGELOG.md"
  tools/check_appstream.sh "$appstream" "$version"
  rc=$?
  [ "$rc" -eq 0 ] || [ "$rc" -eq 77 ] || die "the AppStream file"
  [ -z "$(git ls-remote --tags origin "refs/tags/$tag")" ] || die "$tag is already on GitHub"
  printf '%s\n' "$merge" >"$out/merge"
}

stage_tag() {
  local merge run try
  merge=$(cat "$out/merge")
  if ! git rev-parse -q --verify "refs/tags/$tag" >/dev/null; then
    git -c gpg.format=openpgp tag -s -u "$key" -m "Vermilion Editor $version" "$tag" "$merge" ||
      die "the tag failed"
  fi
  [ "$(git rev-parse "$tag^{commit}")" = "$merge" ] || die "$tag is not on $merge"
  git -c gpg.format=openpgp tag -v "$tag" || die "the tag's signature does not verify"
  git push origin "$tag" || die "the tag was not pushed"
  run=
  for try in $(seq 1 30); do
    run=$(gh run list --workflow=release.yml --branch "$tag" --limit 1 --json databaseId \
      -q '.[0].databaseId' 2>/dev/null)
    [ -n "$run" ] && break
    sleep "$soon"
  done
  [ -n "$run" ] || die "no Release run for $tag after $try tries"
  gh run watch "$run" --exit-status --interval 30 ||
    die "the Release run failed: gh run view $run --log-failed"
}

# A gh with `gh attestation`: the installed one, or GitHub's own, fetched once and checked against
# the SHA-256 written above.
attesting_gh() {
  local dir tmp base
  if gh attestation --help >/dev/null 2>&1; then
    command -v gh
    return
  fi
  dir="${XDG_CACHE_HOME:-$HOME/.cache}/vermilion-release"
  if [ ! -x "$dir/gh_${gh_version}_linux_amd64/bin/gh" ]; then
    tmp=$(mktemp -d) || return 1
    base="https://github.com/cli/cli/releases/download/v$gh_version"
    if ! (cd "$tmp" && curl -fsSLO "$base/gh_${gh_version}_linux_amd64.tar.gz" &&
      printf '%s  %s\n' "$gh_sha256" "gh_${gh_version}_linux_amd64.tar.gz" | sha256sum --check >&2); then
      rm -rf "$tmp"
      return 1
    fi
    mkdir -p "$dir" && tar -xzf "$tmp/gh_${gh_version}_linux_amd64.tar.gz" -C "$dir"
    rm -rf "$tmp"
  fi
  printf '%s\n' "$dir/gh_${gh_version}_linux_amd64/bin/gh"
}

stage_draft() {
  local merge file gh_new
  merge=$(cat "$out/merge")
  # GitHub's own gh, for the draft too: older ones may not find a draft by its tag.
  gh_new=$(attesting_gh) || die "no gh with 'gh attestation' (GitHub's gh $gh_version not fetched)"
  rm -f "$out/SHA256SUMS" "$out/SHA256SUMS.asc" "$out/$name"-*
  "$gh_new" release download "$tag" --dir "$out" --clobber || die "the draft was not downloaded"
  (cd "$out" && sha256sum --check SHA256SUMS) || die "a file does not match SHA256SUMS"
  [ "$(grep -c . "$out/SHA256SUMS")" -eq 3 ] || die "SHA256SUMS does not list three files"
  for file in "$name-amd64.deb" "$name-linux-x86_64.tar.gz" "$name-source.tar.gz"; do
    [ -f "$out/$file" ] || die "the draft has no $file"
  done
  tools/source_tarball.sh "$merge" "$version" "$out/source-check.tar.gz" || die "source_tarball.sh"
  cmp "$out/source-check.tar.gz" "$out/$name-source.tar.gz" ||
    die "the release's source tarball is not tools/source_tarball.sh's of $merge"
  rm -f "$out/source-check.tar.gz"
  [ "$(dpkg-deb -f "$out/$name-amd64.deb" Version)" = "$version-1~ubuntu24.04.1" ] ||
    die "the .deb's version is not $version-1~ubuntu24.04.1"
  for file in "$name-amd64.deb" "$name-linux-x86_64.tar.gz" "$name-source.tar.gz"; do
    "$gh_new" attestation verify "$out/$file" --repo "$repo" >/dev/null ||
      die "the attestation of $file does not verify"
    printf 'attestation verified: %s\n' "$file"
  done
}

stage_publish() {
  local public try keyring gh_new url
  gh_new=$(attesting_gh) || die "no gh with 'gh attestation' (GitHub's gh $gh_version not fetched)"
  gpg --local-user "$key" --detach-sign --armor --yes "$out/SHA256SUMS" || die "signing failed"
  gpg --verify "$out/SHA256SUMS.asc" "$out/SHA256SUMS" || die "the signature does not verify"
  "$gh_new" release upload "$tag" "$out/SHA256SUMS.asc" --clobber ||
    die "SHA256SUMS.asc not uploaded"
  "$gh_new" release edit "$tag" --draft=false || die "the release was not published"
  # As a user sees it: the public files, and the key from the keyserver in a keyring of its own.
  public=$(mktemp -d) || die "mktemp"
  url="https://github.com/$repo/releases/download/$tag"
  for try in $(seq 1 12); do
    curl -fsSL -o "$public/SHA256SUMS" "$url/SHA256SUMS" &&
      curl -fsSL -o "$public/SHA256SUMS.asc" "$url/SHA256SUMS.asc" && break
    sleep "$soon"
  done
  if ! cmp "$public/SHA256SUMS" "$out/SHA256SUMS" ||
    ! cmp "$public/SHA256SUMS.asc" "$out/SHA256SUMS.asc"; then
    die "the public SHA256SUMS or its signature differ"
  fi
  keyring="$public/gnupg"
  mkdir -m 700 "$keyring" || die "mkdir $keyring"
  curl -fsSL "https://keyserver.ubuntu.com/pks/lookup?op=get&search=0x$key" |
    GNUPGHOME="$keyring" gpg --quiet --import || die "the key was not fetched from the keyserver"
  GNUPGHOME="$keyring" gpg --verify "$public/SHA256SUMS.asc" "$public/SHA256SUMS" 2>&1 |
    grep -q 'Good signature' || die "the public signature does not verify with the keyserver's key"
  GNUPGHOME="$keyring" gpgconf --kill gpg-agent
  printf 'public release checked: https://github.com/%s/releases/tag/%s\n' "$repo" "$tag"
  rm -rf "$public"
}

stage_ppa() {
  local sum want
  [ "$(git rev-parse HEAD)" = "$(cat "$out/merge")" ] || die "HEAD is not the merge commit"
  tools/ppa_upload.sh --dry-run || die "the PPA's dry run failed"
  tools/ppa_upload.sh 2>&1 | tee "$out/ppa.txt"
  [ "${PIPESTATUS[0]}" -eq 0 ] || die "the upload failed: $out/ppa.txt"
  sum=$(awk -v f="vermilion_$version.orig.tar.gz" '$2 == f { print $1 }' "$out/ppa.txt")
  want=$(sha256sum "$out/$name-source.tar.gz" | cut -d ' ' -f 1)
  [ "$sum" = "$want" ] || die "the PPA's tarball ($sum) is not the release's ($want)"
}

stage_accepted() {
  local versions try missing
  mapfile -t versions < <(sed -n 's/^source package vermilion_\(.*\)_source\.changes$/\1/p' \
    "$out/ppa.txt")
  [ "${#versions[@]}" -gt 0 ] || die "$out/ppa.txt names no source package"
  for try in $(seq 1 31); do
    missing=$(tools/launchpad_state.sh accepted "${versions[@]}") && break
    [ "$try" -le 30 ] || die "Launchpad does not hold ${missing:-anything it answered} after" \
      "15 minutes: its mail says why an upload was rejected"
    sleep "$poll"
  done
  printf 'accepted by Launchpad: %s\n' "${versions[@]}"
}

# The website: the Pages workflow run on main, which fills in the sizes of this release's files, then
# the live Download page, read as a visitor reads it, which must show this release with its sizes.
stage_site() {
  local since run try url page
  since=$(date -u -d '-30 seconds' +%Y-%m-%dT%H:%M:%SZ)
  gh workflow run pages.yml --ref main || die "the Pages run was not started"
  run=
  for try in $(seq 1 30); do
    run=$(gh run list --workflow=pages.yml --branch main --event workflow_dispatch --limit 5 \
      --json databaseId,createdAt -q "[.[] | select(.createdAt >= \"$since\")][0].databaseId // empty" \
      2>/dev/null)
    [ -n "$run" ] && break
    sleep "$soon"
  done
  [ -n "$run" ] || die "no Pages run after $try tries"
  gh run watch "$run" --exit-status --interval 15 ||
    die "the Pages run failed: gh run view $run --log-failed"
  url=$(gh api "repos/$repo/pages" -q .html_url) && [ -n "$url" ] || die "GitHub Pages has no address"
  url="${url%/}/download.html"
  for try in $(seq 1 11); do
    [ "$try" -le 10 ] || die "the live Download page does not show $tag with its sizes: $url"
    # A query of its own each time, so no cache answers with an older copy.
    page=$(curl -fsSL "$url?release=$tag-$try") && live_site_shows "$page" && break
    sleep "$poll"
  done
  printf 'website checked: %s\n' "$url"
}

# Whether a Download page shows this release: its table names it, and the .tar.gz has a size.
live_site_shows() {
  grep -qF "data-release=\"$tag\"" <<<"$1" &&
    grep -qE "data-size-of=\"$name-linux-x86_64\.tar\.gz\"[^>]*>[0-9]" <<<"$1" &&
    ! grep -E 'data-(program-)?size-of=' <<<"$1" | grep -qF '&ndash;'
}

# Before anything changes: website/ names this release, and GitHub Pages publishes through Actions.
check_site() {
  local build
  tools/site_sizes.sh --names "$tag" website ||
    die "website/ does not name $tag yet: the site's part of the docs sweep is missing"
  build=$(gh api "repos/$repo/pages" -q .build_type 2>/dev/null)
  [ "$build" = workflow ] ||
    die "GitHub Pages does not publish through GitHub Actions (Settings, Pages, Source): '$build'"
}

# The PPA builds of the release before this one: a failed one stops the run before anything changes.
check_previous_builds() {
  local lines failed ok='Successfully built|Needs building|Currently building'
  ok="$ok|Gathering build output|Uploading build|Build for superseded Source"
  lines=$(tools/launchpad_state.sh previous-builds "$version") || {
    printf 'Launchpad did not answer: the builds of the release before are not checked\n'
    return 0
  }
  [ -n "$lines" ] || return 0
  printf 'the PPA builds of %s:\n' "$(head -n 1 <<<"$lines")"
  tail -n +2 <<<"$lines" | sed 's/^/  /'
  failed=$(tail -n +2 <<<"$lines" | grep -v -E "^($ok)"$'\t')
  [ -n "$failed" ] || return 0
  [ "${VERMILION_ALLOW_FAILED_BUILDS-}" != 1 ] ||
    { printf 'going on anyway: VERMILION_ALLOW_FAILED_BUILDS=1\n' && return 0; }
  die "a PPA build of $(head -n 1 <<<"$lines") did not succeed:" \
    "https://launchpad.net/~adamjeremy-sk/+archive/ubuntu/vermilion/+builds" \
    "(VERMILION_ALLOW_FAILED_BUILDS=1 goes on anyway)"
}

# The passphrase, once: a signature made and checked here, so a wrong one stops the run before any
# stage. The key's fingerprint or its primary key's must be the signer.
check_passphrase() {
  local probe
  GPG_TTY=$(tty)
  export GPG_TTY
  say "the signing key: gpg asks for its passphrase once"
  probe=$(mktemp -d) || die "mktemp"
  printf 'release %s\n' "$version" >"$probe/text"
  if ! gpg --local-user "$key" --armor --detach-sign --output "$probe/text.asc" "$probe/text"; then
    rm -rf "$probe"
    die "the key did not sign: the passphrase was not accepted"
  fi
  if ! gpg --status-fd 1 --verify "$probe/text.asc" "$probe/text" 2>/dev/null |
    awk -v k="$key" '$2 == "VALIDSIG" && ($3 == k || $NF == k) { ok = 1 } END { exit !ok }'; then
    rm -rf "$probe"
    die "the test signature does not verify as $key's"
  fi
  rm -rf "$probe"
  printf 'passphrase accepted\n'
}

# A signature every $keep seconds keeps gpg-agent's cache warm (it forgets after ten minutes unused,
# and after two hours in any case). It never asks: when the cache is gone it says so once, and the
# next real signature asks openly.
keep_cached() {
  local warned=0
  while sleep "$keep"; do
    if printf 'keep\n' | gpg --batch --pinentry-mode error --local-user "$key" --detach-sign \
      >/dev/null 2>&1; then
      warned=0
    elif [ "$warned" -eq 0 ]; then
      say "the passphrase is no longer cached: gpg asks for it at the next signature"
      warned=1
    fi
  done
}

# Ends the run, whichever way it ends: stops the keep-alive and its sleep, which hold the output
# open too, then closes this script's output and waits up to 5 s for tee, so that the last lines
# are in the log and on the screen before the script returns (LB-32). The exit status stays.
finish() {
  local n=0
  if [ -n "${warm-}" ]; then
    pkill -P "$warm" 2>/dev/null
    kill "$warm" 2>/dev/null
  fi
  exec >&- 2>&-
  while [ -n "${tee_pid-}" ] && kill -0 "$tee_pid" 2>/dev/null && [ "$n" -lt 50 ]; do
    sleep 0.1
    n=$((n + 1))
  done
}

main() {
  local dry=0 stage remaining
  if [ "${1-}" = --dry-run ]; then
    dry=1
    shift
  fi
  if [ "$#" -lt 1 ] || [ "$#" -gt 2 ]; then
    printf 'usage: tools/release.sh [--dry-run] VERSION [DATE]\n'
    exit 2
  fi
  version=$1
  date=${2:-$(date +%F)}
  if ! [[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+(~(alpha|beta|rc)[0-9]+)?$ ]]; then
    printf 'BAD-VERSION %s: X.Y.Z or X.Y.Z~alphaN, ~betaN, ~rcN\n' "$version"
    exit 2
  fi
  tag="v${version//\~/-}"
  name="vermilion-${version//\~/-}"
  root=$(git -C "$(dirname "$0")" rev-parse --show-toplevel) || exit 2
  cd "$root" || exit 2
  repo=$(git remote get-url origin | sed -E 's#^(https://github.com/|git@github.com:)##' |
    sed 's#\.git$##')
  out="evidence/$tag"
  mkdir -p "$out" || exit 2
  exec > >(tee -a "$out/release.log") 2>&1
  tee_pid=$!
  trap finish EXIT
  say "Vermilion Editor $version ($tag), $repo, $(git branch --show-current)"
  need git gh gpg curl python3 sha256sum cmp dpkg-deb dput dpkg-buildpackage cmake ctest pkill
  gh auth status >/dev/null 2>&1 || die "gh is not logged in: gh auth login"
  remaining=
  for stage in $stages; do
    done_already "$stage" || remaining="$remaining $stage"
  done
  if [[ " $remaining " == *" version "* ]]; then
    check_previous_builds
  fi
  if [[ " $remaining " == *" site "* ]]; then
    check_site
  fi
  if [ "$dry" -eq 1 ]; then
    local copy
    copy=$(mktemp -d) || exit 2
    git archive HEAD CMakeLists.txt debian/changelog "$appstream" docs/CHANGELOG.md |
      tar -x -C "$copy"
    tools/release_version.sh "$copy" "$version" "$date" || die "the version step would fail"
    rm -rf "$copy"
    gpg --list-secret-keys "$key" >/dev/null 2>&1 || die "no secret key $key"
    printf 'dry run: stages left:%s; nothing changed\n' "${remaining:- none}"
    exit 0
  fi
  [ -n "$remaining" ] || {
    printf 'nothing left: %s is released\n' "$version"
    exit 0
  }
  printf 'start %s\n' "$(date -Is)" >>"$out/times.txt"
  check_passphrase
  keep_cached &
  warm=$!
  for stage in $remaining; do
    say "$stage"
    "stage_$stage"
    printf '%s\n' "$stage" >>"$out/stages.done"
  done
  printf 'end %s\n' "$(date -Is)" >>"$out/times.txt"
  say "Vermilion Editor $version is released: https://github.com/$repo/releases/tag/$tag"
}

main "$@"
