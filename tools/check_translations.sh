#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Checks that the program's texts can be translated, and that the translations fit them.
set -u -o pipefail

# Usage: check_translations.sh [--complete]
# Fails when po/vermilion.pot is not what the source gives (tools/update_translations.sh), when a
# text is given to GTK without tr(), when the languages of po/LINGUAS, of the .po files and of
# src/core/languages.h are not the same, and when a .po file is broken. Texts without a translation
# are counted; they show in English, so they fail the check only with --complete, as a release has
# it. Without the package gettext it ends with 77, which the test run takes as skipped.

root=$(cd "$(dirname "$0")/.." && pwd -P) || exit 2
cd "$root" || exit 2
if ! command -v xgettext >/dev/null 2>&1 || ! command -v msgfmt >/dev/null 2>&1; then
  printf 'SKIPPED: xgettext and msgfmt are not installed (package gettext)\n'
  exit 77
fi
fail=0

tools/update_translations.sh --check || fail=1

# The calls that put a text on the screen, with a word of three letters or more in the same line.
calls='(new_with_mnemonic|new_with_label|gtk_label_new|set_label|set_title|set_tooltip_text'
calls="$calls|placeholder_text|label_set_text|g_menu_append|settings_label)"
unmarked=$(grep -rnE "$calls\([^\"]*\"[^\"]*[A-Za-z]{3,}" src/ui src/core src/apps/vermilion \
  --include='*.cpp' --include='*.h' | grep -vE '\btr(_in|_count|_later)?\(')
if [ -n "$unmarked" ]; then
  printf 'NOT-TRANSLATABLE (put the text in tr(), core/translate.h):\n%s\n' "$unmarked"
  fail=1
fi

listed=$(grep '^[a-z]' po/LINGUAS | LC_ALL=C sort)
files=$(for file in po/*.po; do basename "$file" .po; done | LC_ALL=C sort)
offered=$(sed -nE 's/.*\{"([a-zA-Z_]+)", "[^"]+"\}.*/\1/p' src/core/languages.h | grep -vx en |
  LC_ALL=C sort)
if [ "$listed" != "$files" ] || [ "$listed" != "$offered" ]; then
  printf 'LANGUAGES-DIFFER\npo/LINGUAS: %s\npo/*.po: %s\nlanguages.h: %s\n' \
    "$(paste -sd ' ' <<<"$listed")" "$(paste -sd ' ' <<<"$files")" "$(paste -sd ' ' <<<"$offered")"
  fail=1
fi

for language in $listed; do
  if ! told=$(LC_ALL=C msgfmt --check --statistics --output-file=/dev/null "po/$language.po" 2>&1); then
    printf 'BROKEN po/%s.po\n%s\n' "$language" "$told"
    fail=1
  fi
  printf '%-6s %s\n' "$language" "$(tail -n 1 <<<"$told")"
  if [ "${1:-}" = --complete ] && grep -qE 'fuzzy|untranslated' <<<"$told"; then
    fail=1
  fi
done

if [ "$fail" -eq 0 ]; then
  printf 'translations: fine\n'
  exit 0
fi
printf 'translations: NOT FINE\n'
exit 1
