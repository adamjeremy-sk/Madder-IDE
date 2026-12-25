<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk) -->
# Changelog
`vermilion`, `vermilion-ide` and `ctxmon` share one version. Newest first.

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
