# Spell checking
Vermilion can check the spelling of a document as you type, against the dictionaries installed on the system, and it
draws a dotted red line under every word that the dictionary of the document's language does not recognise. Checking
remains off until you turn it on, and it never alters the text by itself.

## Turning it on
- **Check spelling** on the Editor tab of Settings (Tools → Settings…), off by default, is the choice for every
  document that has no choice of its own, and Apply or OK immediately turns checking on or off in each such document
  that is open; see [Settings](settings.md).
- **Tools → Check Spelling** turns checking on or off for the active document alone, which keeps that choice until its
  tab closes, whatever Settings specifies meanwhile; its tick indicates whether the active document is checked, and it
  is unavailable while no document is open.

## What is checked
The document's language, which the status bar displays, decides which of two sets of rules applies:
- **Code rules** apply to the programming languages of GtkSourceView's Source and Script sections, such as C, C++,
  Python, JavaScript and shell scripts, whose comments and strings alone are checked. Inside them a name holding an
  underscore, a digit, a dot or a capital after a small letter (`snake_case`, `main.cpp`, `CamelCase`) is skipped
  whole, and so are a word in capitals only (`NULL`, `TODO`), a printf conversion such as `%s` or `%-5.2f`, and
  `{name}` or `${name}` without a blank inside.
- **Text rules** apply to plain text and every other language, Markdown, HTML and CMake among them: all of the text is
  checked except what the language marks as never checked, such as Markdown's code, and in `snake_case`, `file2` or
  `main.cpp` each run of letters counts as a word.
- Both rules skip an escape such as `\n` or `\u00e9`, any piece of text between two blanks that holds a `/` (a path,
  and so every URL with a scheme), an e-mail address, and a name that begins with `www.`.

A word is a run of letters, with an apostrophe kept inside it when a letter stands on each side, as in "don't". The
visible part of the document is checked first and the remainder afterwards in the background, so typing never waits
for the check; an edited line is checked again once you stop typing for 0.3 seconds, and the check waits while the
document loads or while Replace All works through it.

## The right-click menu
While a document is checked, its right-click menu contains spelling entries for the word clicked, since a right-click
outside the selection first moves the cursor there, and Shift+F10 or the Menu key opens the same menu for the word at
the cursor. On a misspelt word it offers:
- up to five corrections, the best first, or an unavailable "No corrections"; choosing one replaces the word, and Undo
  takes the whole replacement back in one step;
- **Add to Vermilion's Dictionary**, while Vermilion's word list is ticked in Settings, which writes the word into that
  list;
- **Add to Personal Dictionary**, while the personal word list is ticked, which has Enchant add the word to its own
  list for the document's language, a list that other programs using Enchant read too;
- **Ignore All**, after which the word counts as spelt right in every document until Vermilion closes.

The submenu **Language**, present on every word, lists Default, which follows Settings, and each installed dictionary
by its tag, such as `en_GB`, with a tick at the document's own choice. Another choice checks the document again in
that language, which the document keeps until its tab closes, and when no dictionary is installed the submenu says "No
dictionary is installed".

## Next and previous misspelt word
Tools → Next Misspelt Word (F7) selects the next marked word after the cursor and scrolls it into view, continuing
from the start of the text after its end, and Tools → Previous Misspelt Word (Shift+F7) searches backwards in the same
way. The cursor stops at the far end of the word, so the next press continues from there, and "No misspelt words" on
the status bar means that the document has no marked word. Both commands are available only while the active document
is checked, and they find only words already marked, so in a long document they reach the part still unchecked once
the background check has marked it.

## Settings for spelling
The Editor tab of Settings holds four rows for spelling, below Matching brackets:
- **Check spelling**, off by default, makes the choice described above for every document without a choice of its own.
- **Language** lists System, the default, followed by each installed dictionary by its tag; a language chosen earlier
  that is no longer installed remains at the end of the list, and without any dictionary the row says "No dictionary
  is installed" instead.
- **Vermilion's word list**, on by default, counts the words of Vermilion's own list as spelt right and offers Add to
  Vermilion's Dictionary.
- **Personal word list**, on by default, counts the words of Enchant's personal list as spelt right and offers Add to
  Personal Dictionary, whereas with the box off a word that only that list holds is marked.

A document checks in its own language from the right-click menu when that dictionary is installed, and otherwise in
the language of Settings. System, or a language that is not installed, means the first of the system's languages that
has a dictionary, then another dictionary of the same language (`en_US` for a system set to `en_CA`), and finally the
first installed dictionary.

## The word lists
Vermilion's own list is `~/.config/vermilion/words.txt` (or under `$XDG_CONFIG_HOME`), a text file with one word per
line, which any editor can change. A word of at most 100 bytes without a blank counts as it is written, and in two
more forms: a word written in small letters also counts with a first capital or in capitals, and a word with a first
capital also counts in capitals, so "hello" accepts "Hello" and "HELLO", whereas "Hello" never accepts "hello". The
list holds at most 1 MB, and an Add that fails, as on a full list, reports "Could not add" with the word, the file and
the reason on the status bar. Vermilion reads the list at the first check and again whenever its box is turned on, so
a modification made by hand counts after a restart, and a list that cannot be read counts as empty. Enchant keeps its
personal list of each language in `~/.config/enchant/`, in a file named by the language's tag, such as `en_US.dic`.

## Dictionaries
Vermilion checks through Enchant 2, which uses the Hunspell, Nuspell and Aspell dictionaries installed on the system:
the package installs Enchant 2 and recommends `hunspell-en-us`, the US English dictionary, and the installer of the
`.tar.gz` names the package `libenchant-2-2` when Enchant is missing (see [Installing and
updating](installing-and-updating.md)). On Ubuntu, `sudo apt install hunspell-en-gb` adds British English, the
packages of other languages are named the same way, such as `hunspell-de-de` and `hunspell-fr`, and `apt search
hunspell` lists them all. Vermilion asks Enchant for the installed dictionaries once, when it first needs them, so a
dictionary installed afterwards appears at the next start, and without any dictionary nothing is marked.
