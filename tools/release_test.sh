#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Tests tools/release.sh end to end on a throw-away repository, with stand-ins for GitHub and the PPA.
set -u -o pipefail

# Usage: release_test.sh SOURCE_DIR
# A bare clone of SOURCE_DIR plays GitHub's repository, a key made for the test signs, and stand-ins
# on PATH play gh (pull request, CI, merge, the Release run and its draft, publishing), curl (the
# public files, the keyserver, Launchpad, the website), CMake, CTest and gpg-agent's passphrase
# prompt; the PPA upload is a stand-in committed in the throw-away repository. The first run fails
# at CI and must stop after the version stage; the second must skip that stage and finish. Then
# 9.9.10 meets a failed build of 9.9.9, a website not yet updated, GitHub Pages not set to Actions,
# wrong files in its draft and its upload, a wrong passphrase, a rejected upload, a failed Pages run
# and a stale live page. Exits 77 (a skip) without git, gpg or dpkg-deb, or outside a git work tree.

if [ "$#" -ne 1 ]; then
  printf 'usage: release_test.sh SOURCE_DIR\n'
  exit 2
fi
for tool in git gpg dpkg-deb; do
  command -v "$tool" >/dev/null 2>&1 || {
    printf 'SKIP %s is not installed\n' "$tool"
    exit 77
  }
done
source=$(git -C "$1" rev-parse --show-toplevel 2>/dev/null) || {
  printf 'SKIP not in a git work tree\n'
  exit 77
}
tmp=$(mktemp -d) || exit 2
export GNUPGHOME="$tmp/gnupg" STUB="$tmp/stub-state"
# Git's settings of the test alone: a user's own (signing, hooks) must not change what it sees.
export GIT_CONFIG_GLOBAL="$tmp/gitconfig" GIT_CONFIG_NOSYSTEM=1
printf '[user]\n\tname = Release Test\n\temail = test@example.invalid\n' >"$tmp/gitconfig"
trap 'gpgconf --kill gpg-agent 2>/dev/null; rm -rf "$tmp"' EXIT
mkdir -m 700 "$GNUPGHOME" && mkdir -p "$STUB/store" "$tmp/bin" || exit 2
# gpg-agent's passphrase prompt: it answers with the passphrase in $STUB/pin and logs each question.
cat >"$tmp/bin/pinentry-test" <<'EOF'
#!/usr/bin/env bash
echo 'OK Pleased to meet you'
while IFS= read -r line; do
  case "$line" in
  GETPIN*) echo GETPIN >>"$STUB/pinentry.log" && printf 'D %s\nOK\n' "$(cat "$STUB/pin" 2>/dev/null)" ;;
  BYE*) echo OK && exit 0 ;;
  *) echo OK ;;
  esac
done
EOF
chmod +x "$tmp/bin/pinentry-test"
printf 'pinentry-program %s\n' "$tmp/bin/pinentry-test" >"$GNUPGHOME/gpg-agent.conf"
fail=0
expect() {
  if [ "$2" = "$3" ]; then
    printf 'ok   %s\n' "$1"
  else
    printf 'FAIL %s\n--- got\n%s\n--- wanted\n%s\n' "$1" "$2" "$3"
    fail=1
  fi
}

gpg --batch --quiet --passphrase '' --quick-gen-key 'Release Test <test@example.invalid>' \
  ed25519 sign never || exit 2
key=$(gpg --list-secret-keys --with-colons | awk -F: '$1 == "fpr" { print $10; exit }')
# A second key, with the passphrase "right"; the agent forgets it before the runs.
gpg --batch --quiet --pinentry-mode loopback --passphrase right \
  --quick-gen-key 'Release Test Two <two@example.invalid>' ed25519 sign never || exit 2
key2=$(gpg --list-secret-keys --with-colons two@example.invalid | awk -F: '$1 == "fpr" { print $10; exit }')
gpgconf --reload gpg-agent

# GitHub: a bare clone whose main is the source's HEAD; the gate branch adds the release's notes.
git clone --quiet --bare --no-local "$source" "$tmp/origin.git" || exit 2
git -C "$tmp/origin.git" update-ref refs/heads/main "$(git -C "$source" rev-parse HEAD)"
git -C "$tmp/origin.git" for-each-ref --format='%(refname)' refs/tags |
  while read -r ref; do git -C "$tmp/origin.git" update-ref -d "$ref"; done
git clone --quiet --branch main "$tmp/origin.git" "$tmp/work" || exit 2
work="$tmp/work"
git -C "$work" config user.name 'Release Test'
git -C "$work" config user.email test@example.invalid
git -C "$work" config gpg.format openpgp
git -C "$work" switch --quiet -c gate/test
# The scripts as they are in the source's working tree, so that the test checks uncommitted edits.
cp "$source"/tools/*.sh "$work/tools/" || exit 2
awk '!done && /^## / { print "## 9.9.9 (2099-01-02)\n### Fixed\n- A fix.\n"; done = 1 } { print }' \
  "$source/docs/CHANGELOG.md" >"$work/docs/CHANGELOG.md"
# The website names a release, as the docs sweep before it leaves the site: the source's version
# becomes the test's everywhere in its pages.
cp "$source"/website/*.html "$work/website/" || exit 2
site_to() {
  local old
  old=$(sed -n 's/.*data-release="v\([^"]*\)".*/\1/p' "$work/website/download.html" | head -n 1)
  sed -i "s/${old//./\\.}/$1/g" "$work"/website/*.html
}
site_to 9.9.9
cat >"$work/tools/ppa_upload.sh" <<'EOF'
#!/usr/bin/env bash
# The PPA upload's stand-in: the orig tarball line and the source packages, as the real script
# prints them; Launchpad's stand-in then holds the packages.
root=$(git rev-parse --show-toplevel)
if [ "${1-}" = --dry-run ]; then printf 'dry run: nothing uploaded\n'; exit 0; fi
v=$(head -n 1 "$root/debian/changelog" | sed 's/^vermilion (\(.*\)-1).*/\1/')
"$root/tools/source_tarball.sh" HEAD "$v" "$STUB/orig.tar.gz" | sed "s/orig.tar.gz\$/vermilion_$v.orig.tar.gz/"
if [ -f "$STUB/bad-ppa" ]; then printf '%064d  vermilion_%s.orig.tar.gz\n' 0 "$v"; exit 0; fi
for n in 24.04 26.04; do
  printf 'source package vermilion_%s-1~ubuntu%s.1_source.changes\n' "$v" "$n"
  printf '%s-1~ubuntu%s.1\n' "$v" "$n" >>"$STUB/lp-uploaded"
done
# gpg-agent forgets the passphrase while the upload runs: the keep-alive must say so, never ask.
if [ -f "$STUB/forget" ]; then gpgconf --reload gpg-agent && sleep 1; fi
printf 'uploaded 2 source packages\n'
EOF
git -C "$work" add -A tools docs/CHANGELOG.md website &&
  git -C "$work" commit --quiet -m 'The notes of 9.9.9, the site, the scripts and the test PPA' || exit 2
git -C "$work" push --quiet -u origin gate/test || exit 2

# Stand-ins. gh keeps the pull request's state and the release's files under $STUB.
cat >"$tmp/bin/gh" <<'EOF'
#!/usr/bin/env bash
log() { printf '%s\n' "$*" >>"$STUB/gh.log"; }
log "$*"
case "$1 ${2-}" in
"auth status") exit 0 ;;
"attestation --help") exit 0 ;;
"attestation verify") [ -f "$3" ] ;;
"pr view") [ -f "$STUB/pr" ] || exit 1; cat "$STUB/pr" ;;
"pr create")
  echo OPEN >"$STUB/pr"
  while [ "$#" -gt 0 ]; do [ "$1" = --body ] && printf '%s\n' "$2" >"$STUB/pr-body"; shift; done ;;
"pr checks")
  if [ ! -f "$STUB/checks-seen" ]; then touch "$STUB/checks-seen"; echo "no checks reported on the '$3' branch"; exit 1; fi
  if [ -f "$STUB/ci-fails" ]; then echo 'X  CI/Ubuntu 24.04'; exit 1; fi
  echo 'All checks were successful' ;;
"pr merge")
  shift 2; branch=$1; subject=$4; body=$6
  m="$STUB/merge"; rm -rf "$m"
  git clone --quiet --branch main "$ORIGIN" "$m" && cd "$m" && git config user.name GitHub && git config user.email gh@example.invalid &&
    git merge --quiet --no-ff "origin/$branch" -m "$subject" -m "$body" && git push --quiet origin main && echo MERGED >"$STUB/pr" ;;
"run list")
  # The Pages run, once started; otherwise the Release run.
  case "$*" in *pages.yml*) [ -f "$STUB/pages-started" ] && echo 4343 ;; *) echo 4242 ;; esac ;;
"workflow run") [ "$3" = pages.yml ] && touch "$STUB/pages-started" ;;
"api "*/pages)
  case "$*" in
  *build_type*) cat "$STUB/pages-build" 2>/dev/null || echo workflow ;;
  *html_url*) echo https://pages.example.invalid/Vermilion-Editor/ ;;
  esac ;;
"run watch")
  # The Pages run: the live site shows the release, unless it fails.
  if [ "$3" = 4343 ]; then
    rm -f "$STUB/pages-started"
    [ -f "$STUB/pages-fails" ] && exit 1
    cp "$STUB/tag-name" "$STUB/site-live"
    exit 0
  fi
  # The Release workflow: the three files and their sums, from the tag.
  tag=$(cat "$STUB/tag-name"); v=${tag#v}; d="$STUB/store"; rm -rf "$d"/* "$STUB/deb"
  "$WORK/tools/source_tarball.sh" "$tag" "$v" "$d/vermilion-$v-source.tar.gz" >/dev/null || exit 1
  # A workflow that packed another tree: the same name, other bytes.
  if [ -f "$STUB/bad-source" ]; then printf 'other\n' | gzip -n >"$d/vermilion-$v-source.tar.gz"; fi
  mkdir -p "$STUB/deb/DEBIAN" && printf 'Package: vermilion\nVersion: %s-1~ubuntu24.04.1\nArchitecture: amd64\nMaintainer: T <t@example.invalid>\nDescription: test\n' "$v" >"$STUB/deb/DEBIAN/control"
  [ -f "$STUB/bad-deb" ] && sed -i 's/^Version: .*/Version: 0.0.1-1/' "$STUB/deb/DEBIAN/control"
  dpkg-deb --build "$STUB/deb" "$d/vermilion-$v-amd64.deb" >/dev/null || exit 1
  printf 'binary\n' | gzip -n >"$d/vermilion-$v-linux-x86_64.tar.gz"
  (cd "$d" && sha256sum vermilion-* >SHA256SUMS) ;;
"release download") cp "$STUB"/store/* "$5"/ ;;
"release upload") cp "$4" "$STUB/store/" ;;
"release edit") touch "$STUB/published" ;;
*) echo "gh stand-in: unknown $*" >&2; exit 3 ;;
esac
EOF
cat >"$tmp/bin/curl" <<'EOF'
#!/usr/bin/env bash
printf 'curl %s\n' "$*" >>"$STUB/gh.log"
url=${*: -1}; out=
while [ "$#" -gt 0 ]; do [ "$1" = -o ] && out=$2; shift; done
case "$url" in
*keyserver*) gpg --armor --export "$RELEASE_KEY" ;;
*/releases/download/*) [ -f "$STUB/published" ] && cp "$STUB/store/${url##*/}" "$out" ;;
*api.launchpad.net*version=*)
  v=${url##*version=}
  if [ ! -f "$STUB/lp-reject" ] && grep -qxF "${v%%&*}" "$STUB/lp-uploaded" 2>/dev/null; then echo 1; else echo 0; fi ;;
*api.launchpad.net*getPublishedSources*) cat "$STUB/lp-sources.json" 2>/dev/null || echo '{"entries": []}' ;;
*api.launchpad.net*getBuildRecords*) cat "$STUB/lp-builds.json" 2>/dev/null || echo '{"entries": []}' ;;
*pages.example.invalid/Vermilion-Editor/download.html*)
  # The live page: the release the last Pages run published, its files with their sizes; a stale
  # one still shows the placeholder for the .tar.gz, a half-filled one for the .deb.
  [ -f "$STUB/site-live" ] || exit 22
  t=$(cat "$STUB/site-live"); f="vermilion-${t#v}-linux-x86_64.tar.gz"; d="vermilion-${t#v}-amd64.deb"
  printf '<table class="files" data-release="%s">\n' "$t"
  if [ -f "$STUB/site-stale" ]; then printf '<span data-size-of="%s">&ndash;</span>\n' "$f"
  else printf '<span data-size-of="%s">496 kB</span>\n' "$f"; fi
  if [ -f "$STUB/site-half" ]; then printf '<span data-size-of="%s">&ndash;</span>\n' "$d"
  else printf '<span data-size-of="%s">387 kB</span>\n' "$d"; fi ;;
*) exit 22 ;;
esac
EOF
printf '#!/usr/bin/env bash\nexit 0\n' >"$tmp/bin/cmake"
cat >"$tmp/bin/ctest" <<'EOF'
#!/usr/bin/env bash
echo '100% tests passed, 0 tests failed out of 1'
if [ -f "$STUB/skip" ]; then echo '  1/1 Test #1: Display.Test ....***Skipped   0.01 sec'; fi
EOF
printf '#!/usr/bin/env bash\nexit 0\n' >"$tmp/bin/dput"
printf '#!/usr/bin/env bash\nexit 0\n' >"$tmp/bin/dpkg-buildpackage"
chmod +x "$tmp/bin"/* "$work/tools/ppa_upload.sh"
export PATH="$tmp/bin:$PATH" ORIGIN="$tmp/origin.git" WORK="$work" RELEASE_KEY="$key"
export VERMILION_RELEASE_KEY="$key" VERMILION_RELEASE_POLL=0 VERMILION_RELEASE_SOON=0
echo v9.9.9 >"$STUB/tag-name"

# A run whose tests skip one: it stops in the version stage, leaving the version files changed.
touch "$STUB/skip"
(cd "$work" && tools/release.sh 9.9.9 2099-01-02 </dev/null >"$tmp/run0.txt" 2>&1)
expect "a skipped test: exit 1" "$?" 1
expect "a skipped test: the reason" "$(grep -c 'STOPPED: a test was skipped' "$tmp/run0.txt")" 1
expect "a skipped test: no stage done" "$(cat "$work/evidence/v9.9.9/stages.done" 2>/dev/null)" ""
rm "$STUB/skip"

# First run: CI fails after the version stage. The pull request carries a longer account too.
touch "$STUB/ci-fails"
mkdir -p "$work/evidence/v9.9.9" && printf '## Why\nA longer story.\n' >"$work/evidence/v9.9.9/pr-notes.md"
(cd "$work" && tools/release.sh 9.9.9 2099-01-02 </dev/null >"$tmp/run1.txt" 2>&1)
expect "CI fails: exit 1" "$?" 1
expect "CI fails: only the version stage is done" "$(cat "$work/evidence/v9.9.9/stages.done")" version
expect "CI fails: it says how to go on" \
  "$(grep -c 'Run the same command again' "$tmp/run1.txt")" 1
expect "the version commit" "$(git -C "$tmp/origin.git" log -1 --format=%s gate/test)" "Version 9.9.9"
expect "the pull request: the changelog section, then the notes" \
  "$(grep -n -x -e '- A fix.' -e 'A longer story.' "$STUB/pr-body" | cut -d: -f2 | tr '\n' '|')" \
  "- A fix.|A longer story.|"
expect "the version commit is signed off" \
  "$(git -C "$tmp/origin.git" log -1 --format=%b gate/test | grep -c '^Signed-off-by: Release Test')" 1

# Second run: from the pull request on, to the end.
rm "$STUB/ci-fails"
(cd "$work" && tools/release.sh 9.9.9 2099-01-02 </dev/null >"$tmp/run2.txt" 2>&1)
status=$?
expect "second run: exit 0" "$status" 0
[ "$status" -eq 0 ] || sed 's/^/  | /' "$tmp/run2.txt"
expect "second run: every stage done" "$(tr '\n' ' ' <"$work/evidence/v9.9.9/stages.done")" \
  "version pr merge tag draft publish ppa accepted site "
expect "the Pages run is started on main" "$(grep -cx 'workflow run pages.yml --ref main' "$STUB/gh.log")" 1
expect "the live Download page is checked" \
  "$(grep -cx 'website checked: https://pages.example.invalid/Vermilion-Editor/download.html' "$tmp/run2.txt")" 1
expect "the passphrase is checked" "$(grep -cx 'passphrase accepted' "$tmp/run2.txt")" 1
expect "Launchpad holds the upload" "$(grep -c '^accepted by Launchpad: 9.9.9-1~ubuntu' "$tmp/run2.txt")" 2
expect "the version stage is not run again" "$(grep -c '== [0-9:]* version$' "$tmp/run2.txt")" 0
merge=$(git -C "$tmp/origin.git" rev-parse main)
expect "main's newest commit is the merge" "$(git -C "$tmp/origin.git" log -1 --format=%s main)" \
  "Merge gate/test: Vermilion Editor 9.9.9"
expect "the tag is on the merge" "$(git -C "$tmp/origin.git" rev-parse 'v9.9.9^{commit}')" "$merge"
expect "the tag is signed" "$(git -C "$work" tag -v v9.9.9 >/dev/null 2>&1; echo $?)" 0
expect "the gate branch is gone from GitHub" "$(git -C "$tmp/origin.git" branch --list gate/test)" ""
expect "the release is published with its signature" \
  "$([ -f "$STUB/published" ] && gpg --verify "$STUB/store/SHA256SUMS.asc" "$STUB/store/SHA256SUMS" 2>/dev/null && echo yes)" yes
expect "the PPA's tarball is the release's" "$(grep -c 'orig.tar.gz' "$work/evidence/v9.9.9/ppa.txt")" 1
expect "the clock" "$(cut -d ' ' -f 1 "$work/evidence/v9.9.9/times.txt" | tr '\n' ' ')" "start start start end "
expect "the version in main" "$(git -C "$tmp/origin.git" show main:CMakeLists.txt | grep -c 'VERSION 9.9.9 LANGUAGES')" 1

# A third run finds nothing left to do.
(cd "$work" && tools/release.sh 9.9.9 2099-01-02 </dev/null >"$tmp/run3.txt" 2>&1)
expect "third run: nothing left" "$? $(grep -c 'nothing left' "$tmp/run3.txt")" "0 1"

# The next release, whose draft holds a source tarball that is not the merge commit's: it stops
# at the draft, before anything is signed or published.
git -C "$work" switch --quiet -c gate/test2 &&
  awk '!done && /^## / { print "## 9.9.10 (2099-01-03)\n### Fixed\n- Another fix.\n"; done = 1 } { print }' \
    "$work/docs/CHANGELOG.md" >"$tmp/notes" && mv "$tmp/notes" "$work/docs/CHANGELOG.md" &&
  git -C "$work" commit --quiet -a -m 'The notes of 9.9.10' && git -C "$work" push --quiet -u origin gate/test2 &&
  rm -f "$STUB/pr" "$STUB/published" && touch "$STUB/bad-source" && echo v9.9.10 >"$STUB/tag-name" || exit 2
# A build of 9.9.9 failed in the PPA: the dry run and the run stop before anything changes. The
# PPA already holds a 9.9.10 too, which is not the release before.
printf '{"entries": [{"source_package_version": "9.9.10-1~ubuntu24.04.1", "status": "Pending", "date_created": "2099-01-03T00:00:00"}, {"source_package_version": "9.9.9-1~ubuntu24.04.1", "status": "Published", "date_created": "2099-01-02T00:00:00"}]}\n' >"$STUB/lp-sources.json"
printf '{"entries": [{"source_package_version": "9.9.9-1~ubuntu24.04.1", "buildstate": "Failed to build", "title": "build of 9.9.9 on 24.04"}, {"source_package_version": "9.9.9-1~ubuntu26.04.1", "buildstate": "Successfully built", "title": "build of 9.9.9 on 26.04"}]}\n' >"$STUB/lp-builds.json"
(cd "$work" && tools/release.sh --dry-run 9.9.10 2099-01-03 </dev/null >"$tmp/run4a.txt" 2>&1)
expect "a failed build of 9.9.9: the dry run stops" \
  "$? $(grep -c 'STOPPED: a PPA build of 9.9.9 did not succeed' "$tmp/run4a.txt")" "1 1"
(cd "$work" && tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run4b.txt" 2>&1)
expect "a failed build of 9.9.9: the run stops before the passphrase and the stages" \
  "$? $(grep -c 'STOPPED: a PPA build' "$tmp/run4b.txt") $(grep -c 'passphrase' "$tmp/run4b.txt") $(cat "$work/evidence/v9.9.10/stages.done" 2>/dev/null | wc -l)" \
  "1 1 0 0"
# The website still names 9.9.9: the dry run stops before anything changes. Then GitHub Pages is not
# set to publish through Actions: the same. Then the site is updated, and Pages set.
(cd "$work" && VERMILION_ALLOW_FAILED_BUILDS=1 tools/release.sh --dry-run 9.9.10 2099-01-03 </dev/null >"$tmp/run4c.txt" 2>&1)
expect "a website not yet updated: the dry run stops" \
  "$? $(grep -c 'STOPPED: website/ does not name v9.9.10 yet' "$tmp/run4c.txt") $(grep -c 'names the release v9.9.9, not v9.9.10' "$tmp/run4c.txt")" "1 1 1"
site_to 9.9.10 && git -C "$work" commit --quiet -a -m 'The site of 9.9.10' && git -C "$work" push --quiet || exit 2
echo legacy >"$STUB/pages-build"
(cd "$work" && VERMILION_ALLOW_FAILED_BUILDS=1 tools/release.sh --dry-run 9.9.10 2099-01-03 </dev/null >"$tmp/run4d.txt" 2>&1)
expect "GitHub Pages not set to Actions: the dry run stops" \
  "$? $(grep -c "STOPPED: GitHub Pages does not publish through GitHub Actions (Settings, Pages, Source): 'legacy'" "$tmp/run4d.txt")" "1 1"
rm "$STUB/pages-build"
(cd "$work" && VERMILION_ALLOW_FAILED_BUILDS=1 tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run4.txt" 2>&1)
expect "a foreign source tarball: exit 1" "$?" 1
expect "no notes file: the changelog section alone" \
  "$(grep -c -x -e '- Another fix.' -e 'A longer story.' "$STUB/pr-body")" 1
expect "a failed build of 9.9.9: VERMILION_ALLOW_FAILED_BUILDS=1 goes on" \
  "$(grep -c 'going on anyway' "$tmp/run4.txt")" 1
expect "a foreign source tarball: stopped at the draft" \
  "$(tr '\n' ' ' <"$work/evidence/v9.9.10/stages.done")" "version pr merge tag "
expect "a foreign source tarball: the reason" \
  "$(grep -c "STOPPED: the release's source tarball is not" "$tmp/run4.txt")" 1
expect "a foreign source tarball: nothing published" "$([ -f "$STUB/published" ] && echo published)" ""
# Then a .deb of another version, then a PPA upload of another tarball, each stopping its stage.
# The stand-in's Release run is made again for each, as a re-run of the workflow would.
rm "$STUB/bad-source" && touch "$STUB/bad-deb" && gh run watch 4242 || exit 2
(cd "$work" && tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run5.txt" 2>&1)
expect "a .deb of another version: stopped" "$? $(grep -c "STOPPED: the .deb's version" "$tmp/run5.txt")" "1 1"
rm "$STUB/bad-deb" && gh run watch 4242 && touch "$STUB/bad-ppa" || exit 2
(cd "$work" && tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run6.txt" 2>&1)
expect "a PPA tarball of other bytes: stopped" \
  "$? $(grep -c "STOPPED: the PPA's tarball" "$tmp/run6.txt") $(tail -n 1 "$work/evidence/v9.9.10/stages.done")" \
  "1 1 publish"
rm "$STUB/bad-ppa"
# A wrong passphrase stops the run before the stage that is left.
echo wrong >"$STUB/pin"
(cd "$work" && VERMILION_RELEASE_KEY="$key2" tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run7a.txt" 2>&1)
expect "a wrong passphrase: stopped before the stage" \
  "$? $(grep -c 'STOPPED: the key did not sign' "$tmp/run7a.txt") $(grep -c '== [0-9:]* ppa$' "$tmp/run7a.txt") $(tail -n 1 "$work/evidence/v9.9.10/stages.done")" \
  "1 1 0 publish"
# The right one: accepted, asked once; the cache lost during the upload is reported, never asked
# for; then Launchpad holds no package of the upload, so the run stops at the last stage.
echo right >"$STUB/pin" && : >"$STUB/pinentry.log" && touch "$STUB/forget" "$STUB/lp-reject"
(cd "$work" && VERMILION_RELEASE_KEY="$key2" VERMILION_RELEASE_KEEP=0.3 tools/release.sh 9.9.10 2099-01-03 \
  </dev/null >"$tmp/run7b.txt" 2>&1)
expect "the right passphrase: accepted" "$? $(grep -cx 'passphrase accepted' "$tmp/run7b.txt")" "1 1"
expect "the keep-alive says once that the cache is gone" "$(grep -c 'no longer cached' "$tmp/run7b.txt")" 1
expect "the keep-alive never asks" "$(grep -c GETPIN "$STUB/pinentry.log")" 1
expect "a rejected upload: stopped at Launchpad's stage" \
  "$(grep -c 'STOPPED: Launchpad does not hold 9.9.10-1~ubuntu' "$tmp/run7b.txt") $(tail -n 1 "$work/evidence/v9.9.10/stages.done")" \
  "1 ppa"
rm "$STUB/forget" "$STUB/lp-reject"
# The Pages run fails: the release stops at the site's stage, everything else done.
touch "$STUB/pages-fails"
(cd "$work" && tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run8.txt" 2>&1)
expect "a failed Pages run: stopped at the site's stage" \
  "$? $(grep -c 'STOPPED: the Pages run failed: gh run view 4343' "$tmp/run8.txt") $(tail -n 1 "$work/evidence/v9.9.10/stages.done")" \
  "1 1 accepted"
# Then the live page keeps showing a placeholder: stopped again.
rm "$STUB/pages-fails" && touch "$STUB/site-stale"
(cd "$work" && tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run9.txt" 2>&1)
expect "a stale live page: stopped" \
  "$? $(grep -c 'STOPPED: the live Download page does not show v9.9.10 with its sizes' "$tmp/run9.txt") $(tail -n 1 "$work/evidence/v9.9.10/stages.done")" \
  "1 1 accepted"
rm "$STUB/site-stale" && touch "$STUB/site-half"
(cd "$work" && tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run9b.txt" 2>&1)
expect "a half-filled live page: stopped" \
  "$? $(grep -c 'STOPPED: the live Download page does not show v9.9.10 with its sizes' "$tmp/run9b.txt")" "1 1"
rm "$STUB/site-half"
(cd "$work" && tools/release.sh 9.9.10 2099-01-03 </dev/null >"$tmp/run10.txt" 2>&1)
expect "9.9.10 at last" "$? $(tail -n 1 "$work/evidence/v9.9.10/stages.done")" "0 site"
exit "$fail"
