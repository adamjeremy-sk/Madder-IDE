<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk) -->
# Changelog
Every release of Vermilion Editor, newest first.

## 0.9.0 (2026-12-24)
The version goes from 0.1.8 to 0.9.0 because the editor and the IDE are two projects from now on, each with a repository and versions of its own, and what is left for the editor is the way to its 1.0.0.
### Added
- A new look, and it is the default: rounded, flat controls in the style of GTK 4, light or dark as your desktop is. The look so far stays, as Classic System, Classic Light and Classic Dark in Settings, Appearance tab.
- Typewriter mode, in Settings, Editor tab: the cursor's line stays in the middle of the window while the text moves past it. A second box, Centre on a click, does the same for a click with the mouse. Both are off until you turn them on.
- Merge, on the bar that appears when a file changed on disk while you were editing it: the file's changes go into your text, and where you changed the same lines you decide in the Compare window, one place after the other. Until all of them are decided the bar counts them, and a save asks first. One Undo takes the merge back, and after any Undo the next save asks before it writes over the file.
- The Compare window takes changes into the document on its right, from the file, the last tab or the clipboard: buttons beside each change, and Use Left (Alt+L) and Use Both (Alt+B) for the current one. Ctrl+Z takes the latest choice back.
- The Compare window has line numbers, marks the words that differ within a changed line, and says so when one of the two texts has changed since the comparison.
- Files dragged from a file manager and dropped on the window open, each in its own tab.
- File > Print... (Ctrl+P) and File > Print Preview (Ctrl+Shift+P), and Edit > Insert Page Break (Ctrl+Enter).
- View > Zoom In, Zoom Out and Normal Size (Ctrl++, Ctrl+-, Ctrl+0, or Ctrl and the mouse wheel).
- The menus, windows and messages in German, Spanish, French, Indonesian, Brazilian Portuguese and Russian: in your system's language, or in the one chosen with Language in Settings, Appearance tab. The manual stays in English. Each translation is a first version that no native speaker has read yet, and Settings has a link for reporting what is wrong or sounds odd.
- Tools > Rearview Diff (Ctrl+Shift+D) compares the active document with the last tab you were in, which carries a small folded corner.
- Tools > Compare with Clipboard compares the selection, or the whole document, with the text on the clipboard.
### Changed
- The Tab key types a tab in makefiles and in files that are indented with tabs, and Indent with in Settings, Editor tab, chooses for every other text. Until now it always typed spaces. The status bar shows which it is.
- Moving a line with Alt+Up and Alt+Down, now in the Edit menu too, no longer leaves it selected.
- The Compare window folds only stretches of ten or more unchanged lines, until now four, and opens no larger than the screen.
- Colour mode in Settings is named Theme. A light or dark mode that you chose in an earlier version keeps its look; System now picks the new Light or Dark, and Classic System the ones it picked before.
- A file inside one of the encrypted projects that our coming IDE makes is refused, with a message, and no longer handed to that program. The files in an encrypted disk image made by another program open in tabs as usual.
- Ctrl+Shift+D, the key of Rearview Diff, no longer opens the GTK Inspector, a tool for developers. Ctrl+Shift+I still does.
### Fixed
- When a file does not hold what was just saved, as on a failing disk or a faulty network share, the tab keeps your text and a bar offers Save Again, Reload and Show diff. Until now such a file was reloaded over the text. Saving while a tab or the window closes waits for the same check.
- Text that Undo brought back after a save could count as saved: the tab showed no mark, and closing asked nothing. The text itself now decides whether a document is saved.
- Undo works directly after a Replace All. Until now Ctrl+Z did nothing there before something was typed.
- Undoing a Replace All with thousands of matches no longer stops the window for seconds.
- A save through a symbolic link replaces the file it points to only once the new one is complete, as every other save does. Until now it wrote into the old file, which a full disk or a crash at that moment could leave cut off.
- A save in place that fails halfway, as for a file with several names on a full disk, leaves the document marked as unsaved, with a recovery copy.
- A text with a paragraph separator (U+2029), an invisible character that sometimes comes with pasted text, is no longer changed by a save: the save is refused, and the message says how to find the character.
- After a menu closes, the keyboard goes back to the text: what was typed next was lost until a click.
- A network share that does not answer no longer freezes the window at a start, in File > Open Recent or for a name on the command line. The other files open at once, the status bar names the one still waited for, and it opens in its place when it answers.
- A quit while the Compare window displays a recovery copy no longer empties the list of tabs to reopen.
- `vermilion --diff` no longer freezes an open editor when one of its files lies on such a share.
- Replace and Replace All no longer change a read-only document, which could not be saved afterwards.
- On a system in another language than English, spell checking treated many kinds of code as plain text and marked words outside comments and strings.
- On a busy computer the Help window could stop short of the heading or the match it scrolled to.

## 0.1.8 (2026-12-20)
### Added
- Spell checking, off until Check spelling in Settings, Editor tab, turns it on for every document, or Tools > Check Spelling for the active one: a dotted red line marks each misspelt word in the comments and strings of code and in all of a text.
- The right-click menu of a misspelt word offers up to five corrections, Add to Vermilion's Dictionary, Add to Personal Dictionary and Ignore All, and its Language submenu sets the document's own language.
- Tools > Next Misspelt Word (F7) and Previous Misspelt Word (Shift+F7) select the next or previous marked word, going round the ends of the text.
- The Editor tab of Settings chooses the spelling language and whether Vermilion's word list, `~/.config/vermilion/words.txt`, and the personal list that Enchant keeps for every program count as spelt right.
- The manual's topic Spell checking, which also says how to install the dictionary of another language.
### Changed
- The light editor is now a beta: its planned features for 0.1.x are complete, and the releases from 0.1.1 to 0.1.7 brought fixes and hardening.
- Vermilion needs Enchant 2 (`libenchant-2-2`), and the package recommends `hunspell-en-us`, the US English dictionary.
- A file inside an open LUKS2 disk image, an encrypted container kept in a file, no longer opens in a tab: it is handed to Vermilion IDE, or refused with the reason when the IDE is missing or does not take it, and Save As and `--diff` refuse it too.

## 0.1.7 (2026-12-15)
### Fixed
- A file with a part that is invalid in UTF-16 or Windows-1252, such as half of a surrogate pair, opens read-only with that part shown as escapes, as invalid UTF-8 already did, instead of not opening at all.
- File > Open no longer freezes the window when a network share does not answer.
- Crash recovery refuses a link in the place of its own two folders, so the copies of unsaved text cannot be redirected elsewhere.
- The package changes and removes only its own entry in apt's list of sources, whatever else the file holds, and never takes another PPA for its own.
- A file whose date lies impossibly far away, as an archive can give it, no longer overflows the editor's arithmetic.

## 0.1.6 (2026-12-13)
### Fixed
- A file name holding terminal control codes no longer changes the terminal it is named in: the messages of the command line show such characters as codes, for example `\u001b`.
- A start reopens at most 50 tabs, the one that was active always among them, and the status bar counts the files left closed.
- `settings.ini` and `state.ini` are read only when they are ordinary files of 256 KiB at most: a larger one is set aside as damaged, and a pipe, a device or a folder in their place no longer stalls the start.

## 0.1.5 (2026-12-12)
### Fixed
- A file rewritten between the editor's reads of it is now noticed: opening, reloading and Encoding > Reopen as read the file once and show exactly the bytes they checked, and a save reads the file back and compares it with the saved text.
- Encoding > Reopen as no longer hangs a tab when a named pipe or a device has taken the file's place: the file is checked as an open checks it, and refused at once.
- A device given as a file is refused before it is opened.
- The package pins its PPA whenever a source lists it, also one added with `add-apt-repository`, and never replaces a pin file of your own.
- A regular-expression search too costly to finish now says "Search stopped: the pattern is too costly here" instead of reporting no match, in the editor and in the Help window.
### Added
- File > Reload from Disk, the Reload of the bar shown for a changed file, and Encoding > Reopen as ask before reading a file over the large-file limit, as opening it does.
### Changed
- The manual says how a file named `--help`, `--version` or `--gapplication-service` among the names a wildcard gives acts as an option, and how to avoid it.

## 0.1.4 (2026-12-11)
### Fixed
- A file changed on purpose so that it keeps its old hash is now noticed: the file hash is SipHash-2-4, with a secret key made at every start, in place of `vh64`.
- A named pipe, a device or a folder opened as a file no longer hangs the editor: File > Open refuses them at once, and the editor reads only regular files, no further than their size.
- Closing a tab or quitting no longer waits on a file that cannot be read: after 5 seconds the usual question is asked.
- The PPA that the package adds now serves only `vermilion`: an apt pin gives every other package from it the lowest priority.
### Added
- A question before opening a file over the large-file limit, 100 MB unless changed in Settings, Files tab.
### Changed
- The manual's crash-recovery topic says that recovery copies are not encrypted.

## 0.1.3 (2026-12-10)
### Fixed
- `--make-default` and `--revert-default` keep the rest of `~/.config/mimeapps.list` as it was: its permissions, its comments, other programs' settings and, when the file is a link, the link.
- `--make-default` changes nothing when `mimeapps.list` cannot be read as a list of default programs.
- A recovery copy larger than any the editor writes, about 400 MB, is no longer read.
### Added
- Search keywords in the menu entry, so a menu search for "code" or "plain text" finds the editor.
- `debian/watch`, so `uscan` finds new releases.

## 0.1.2 (2026-12-09)
### Fixed
- `vermilion *` no longer changes your default programs when the folder holds a file named `--make-default` or `--revert-default`: the two options count only as the sole argument.
- `--` ends the options: every argument after it is a file name, with `--diff` too.
- Reopening a changed document in another encoding now says that only Discard Changes and Reopen loses your unsaved changes.
### Changed
- About, the manual page and the package link to the public repository again.

## 0.1.1 (2026-12-08)
### Changed
- About, the manual page and the package linked to a new repository address, which is no longer public; the next release links here again.
- The contributor documents moved into `docs/`.

## 0.1.0 (2026-12-08)
### Added
- vermilion: first release of the light editor, the same program as 0.1.0~rc2.
- A `.tar.gz` that installs the editor without the PPA, with `install.sh` and its `--uninstall`.
- Releases on GitHub, with checksums, a signature and build attestations.
### Changed
- The source tarball leaves out the coding agent's settings and a writing aid used for the docs.

## 0.1.0~rc2 (2026-12-07)
### Added
- vermilion: the package asks whether to keep Vermilion updated through its PPA.
### Fixed
- Fixed a test bug that broke some package builds.

## 0.1.0~rc1 (2026-12-06)
### Added
- vermilion: first release candidate of the light editor.
- Tabs, syntax colours, auto-indent and bracket matching.
- Find, Replace with regular expressions, and Go to Line.
- Encodings and line endings kept as found.
- Reload or warn when a file changes on disk.
- Compare with Disk, and `vermilion --diff`.
- Crash recovery of unsaved text.
- Open Recent, and the last tabs reopened at start.
- Settings: colour mode, font, tab width, start size.
- The manual in Help (F1).
- `--make-default` and `--revert-default`.
- Packages for Ubuntu 24.04, 26.04 and 26.10 through the PPA.
