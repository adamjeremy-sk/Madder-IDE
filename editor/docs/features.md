<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk) -->
# Features
What the light editor `vermilion` does today, in brief: the [manual](manual/index.md) describes every feature in full, the [roadmap](roadmap.md) lists the ones still to come, and the [comparison](about/comparison.md) sets it beside other editors.
The light editor is one of three separate programs over one code base and one version number, each installed on its own. The IDE `vermilion-ide` follows in packages of its own from version 0.2.0 and the model monitor `ctxmon` from version 0.4.0, while the light editor carries on beside them.

- **Starts in about 0.2 seconds:** the editor is native C++17, written directly on GTK 4 and GtkSourceView 5, with no Electron, browser engine or language binding between it and your desktop.
- **Small and light:** the program is native code on the GTK 4 and GtkSourceView 5 of your system, so it brings no browser engine or runtime of its own to download, load or keep in memory.
- **[Your work survives a crash](manual/crash-recovery.md):** every edited document is copied a moment after you stop typing and offered back at the next start, and a failed save cannot damage your file, because the text goes into a new file that replaces the old one only once it is complete and is then read back to check it.
- **[Your files stay as they were](manual/encodings-and-line-endings.md):** encodings and line endings are kept as found, and a file that another program changes [reloads by itself](manual/files-changed-on-disk.md), or asks first when you have unsaved edits.
- **[Side-by-side compare](manual/comparing-with-disk.md):** a document beside its file on disk, or two files with `vermilion --diff`, with the changed lines coloured and F3 moving between the differences.
- **The editing essentials:** tabs, syntax colours for every language that GtkSourceView recognises, automatic indentation, matching brackets, and [Find and Replace](manual/search-and-replace.md) with regular expressions and their groups.
- **[Spell checking](manual/spell-checking.md):** a dotted red line under each misspelt word in the comments and strings of code and in all of a text, through your system's Hunspell, Nuspell or Aspell dictionaries. The right-click menu offers corrections, and F7 goes to the next misspelt word.
- **[Keyboard first](manual/shortcuts.md):** every command sits in a menu that displays its shortcut, so the editor needs no toolbar and your hands can stay on the keyboard.
- **[A classic look](manual/settings.md):** one style in the manner of Windows 2000, in a light or a dark palette, or following your desktop's choice.
- **[The manual inside](manual/help.md):** F1 opens the whole manual in its own window, with contents, a search and Back and Forward.

## In development
- **Encrypted projects, for the IDE:** a project in a container of its own, named by random digits, encrypted with AES-256 and locked when you close it, leave it idle or put the computer to sleep. Its core and the guard that locks it for you are built and have passed rounds of attacks on three Ubuntu releases, it comes with version 0.2.0, and [a page of its own](about/encrypted-projects.md) describes how it is secured and how it has been tested.
