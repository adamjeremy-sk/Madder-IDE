#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# Collects the texts of the program into po/vermilion.pot and brings every po/*.po up to date.
set -u -o pipefail

# Usage: update_translations.sh [--check]
# The texts are the literals given to tr(), tr_count(), tr_in() and tr_later() (core/translate.h)
# and the labels of the menus. A text with a {name} in it is marked, so that msgfmt refuses a
# translation that lacks the name. With --check nothing is written: the script fails when
# vermilion.pot is not what the source gives, and prints what differs. Needs xgettext and msgmerge
# (package gettext) and the rules of GTK's .ui files (libgtk-4-dev).

root=$(cd "$(dirname "$0")/.." && pwd -P) || exit 2
cd "$root" || exit 2
work=$(mktemp -d "${TMPDIR:-/tmp}/vermilion-texts.XXXXXX") || exit 2
trap 'rm -rf "$work"' EXIT
pot=po/vermilion.pot

mapfile -t sources < <(grep -rlE '\b(tr|tr_count|tr_in|tr_later)\(' src --include='*.cpp' \
  --include='*.h' | grep -v '^src/core/translate\.' | LC_ALL=C sort)
common=(--from-code=UTF-8 --add-comments=Translators: --package-name=vermilion
  --msgid-bugs-address=https://github.com/adamjeremy-sk/Vermilion-Editor/issues
  '--copyright-holder=Adam Hainstock (@adamjeremy-sk)' --add-location=file --no-wrap)
xgettext "${common[@]}" --language=C++ --keyword --keyword=tr --keyword=tr_later \
  --keyword=tr_count:1,2 --keyword=tr_in:1c,2 --output="$work/code.pot" "${sources[@]}" || exit 1
xgettext "${common[@]}" --join-existing --output="$work/code.pot" src/ui/resources/menus.ui || exit 1

# The date would make every run differ; the flag is what xgettext cannot see by itself.
python3 - "$work/code.pot" "$work/new.pot" <<'PY' || exit 1
import re, sys

blocks = open(sys.argv[1], encoding='utf-8').read().split('\n\n')
head = """# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
# The texts of Vermilion Editor, collected by tools/update_translations.sh.
#
"""
header = blocks[0][blocks[0].index('msgid ""'):]
header = re.sub(r'"POT-Creation-Date:[^\n]*\n', '', header)
out = [head + header]
for block in blocks[1:]:
    text = ''.join(re.findall(r'^(?:msgid|msgid_plural)? ?"(.*)"$', block, re.M))
    lines = [line for line in block.split('\n') if not line.startswith('#,')]
    if re.search(r'\{[a-z_]+\}', text):
        at = next(i for i, line in enumerate(lines) if line.startswith('msg'))
        lines.insert(at, '#, python-brace-format')
    out.append('\n'.join(lines))
open(sys.argv[2], 'w', encoding='utf-8').write('\n\n'.join(out).rstrip('\n') + '\n')
PY

if [ "${1:-}" = --check ]; then
  if ! diff -u "$pot" "$work/new.pot"; then
    printf 'OUT-OF-DATE %s: run tools/update_translations.sh\n' "$pot"
    exit 1
  fi
  printf 'UP-TO-DATE %s\n' "$pot"
  exit 0
fi
cp "$work/new.pot" "$pot" || exit 1
grep '^[a-z]' po/LINGUAS | while read -r language; do
  if [ -f "po/$language.po" ]; then
    msgmerge --quiet --update --backup=none --no-wrap --add-location=file "po/$language.po" "$pot" || exit 1
  fi
done
printf '%s texts in %s\n' "$(($(grep -c '^msgid ' "$pot") - 1))" "$pot"
