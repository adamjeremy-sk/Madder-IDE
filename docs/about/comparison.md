# Comparison
*Data updated on 2026/12/22*

This page compares Vermilion with four editors that people on Linux are likely to weigh against it: GNOME Text Editor, Mousepad, KWrite and gedit.

Each column describes the editor's latest release as its developers distribute it, so that a feature counts even if it has to be activated first, and a plugin counts when it is included with the editor, but not when it has to be installed separately. The rows cover what people generally expect of such editors as well as what sets one of them apart, whether or not Vermilion offers it. A dash (—) means that the editor does not have the feature, Optional that the editor does it by itself only once it has been turned on, and Separate that it has to be installed separately. A translation is counted when at least half of the interface's text is translated.

## The editors
|  | Vermilion | GNOME Text Editor | Mousepad | KWrite | gedit |
| --- | --- | --- | --- | --- | --- |
| Latest release | 0.9.0 (2026-12-24) | 51.0 (2026-09-14) | 0.7.1 (2026-12-22) | 26.12.0 (2026-12-10) | 51.1 (2026-11-23) |
| Stage | Beta | Stable | Stable | Stable | Stable |
| Homepage | [vermilioneditor.org](https://www.vermilioneditor.org/) | [apps.gnome.org](https://apps.gnome.org/TextEditor/) | [docs.xfce.org](https://docs.xfce.org/apps/mousepad/start) | [apps.kde.org](https://apps.kde.org/kwrite/) | [gedit-text-editor.org](https://gedit-text-editor.org/) |
| Project page | [GitHub](https://github.com/adamjeremy-sk/Vermilion-Editor) | [GNOME GitLab](https://gitlab.gnome.org/GNOME/gnome-text-editor) | [Xfce GitLab](https://gitlab.xfce.org/apps/mousepad) | [KDE Invent](https://invent.kde.org/utilities/kate) | [GNOME GitLab](https://gitlab.gnome.org/World/gedit/gedit) |
| Made by | Adam Hainstock | The GNOME Project | The Xfce project | KDE | The gedit team |
| Licence | GPL-3.0-or-later | GPL-3.0-or-later | GPL-2.0-or-later | LGPL and GPL | GPL-2.0-or-later |
| Written in | C++17 | C | C | C++ | C |
| Interface | GTK 4 | GTK 4, libadwaita | GTK 3 | Qt 6 | GTK 3 |
| Platforms | Linux | Linux | Linux | Linux | Linux, macOS, Windows |
| Translations | 6 | 56 | 57 | ~50 | 91 |
| Crash recovery | Yes | Yes | Yes | Partly | — |
| Safe saves | Yes | Yes | Yes | — | Yes |
| Saves checked | Yes | — | — | — | — |
| Tabs reopened | Optional | Yes | Optional | — | — |
| Automatic reload | Yes | — | Optional | Optional | — |
| Merging with the disk | Yes | — | — | — | — |
| Side-by-side compare | Yes | — | — | Yes | — |
| Split view | — | — | — | Yes | Partly |
| Several cursors | — | — | — | Yes | — |
| Code folding | — | — | — | Yes | — |
| Overview map | — | Yes | — | Yes | — |
| Typewriter mode | Optional | — | — | Optional | — |
| Snippets | — | Yes | — | — | — |
| `.editorconfig` | — | Yes | — | Yes | — |
| Word completion | — | — | — | Yes | Yes |
| Word count | — | Yes | — | Yes | Yes |
| Protected files | — | Yes | Yes | Yes | Yes |
| Replace across tabs | — | — | Yes | — | — |
| File browser | — | — | — | — | Yes |
| Vi keys | — | Yes | — | Yes | — |
| Spell checking | Yes | Yes | Yes | Yes | Yes |
| Printing | Yes | Yes | Yes | Yes | Yes |
| Plugins | — | — | Yes | — | Yes |
| Manual | Built-in | Help viewer | Online | Help viewer | Help viewer |
| Usage statistics | — | — | — | Optional | — |

Where a cell says Partly, KWrite brings back the changes to files that were already saved but no new documents, and gedit places groups of tabs side by side rather than one file twice. KWrite compares texts only where Git is installed, and holds the cursor's line in the middle once its Autocenter cursor setting is high enough. Safe saves leave the old file as it was when a save fails, checked ones are read back and compared with the text, and protected files are those that need an administrator's password.

## Where the facts come from
The versions and features come from each project's own source code, documentation and release announcements, consulted on the date above, and an AI agent that had not written the page then checked the cells against these sources. The project page is the place where an editor's source code is developed, which KWrite shares with Kate. If a cell is wrong or out of date, please [open an issue](https://github.com/adamjeremy-sk/Vermilion-Editor/issues/new/choose).
