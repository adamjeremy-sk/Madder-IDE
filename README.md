<p align="center">
  <img src="https://raw.githubusercontent.com/adamjeremy-sk/Vermilion-Editor/main/res/vedt/vermilion-icon.svg" width="160" alt="Vermilion Editor icon">
</p>

<h1 align="center">Vermilion Editor</h1>

<p align="center"><em>All of the editor, none of the platform</em></p>

<p align="center">
  <a href="https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/roadmap.md"><strong>Progress</strong></a>: <code>███████░░░░░░░░░░░░░</code> 36%
</p>

<p align="center">
  <a href="https://github.com/adamjeremy-sk/Vermilion-Editor/actions/workflows/ci.yml"><img src="https://github.com/adamjeremy-sk/Vermilion-Editor/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="https://github.com/adamjeremy-sk/Vermilion-Editor/tree/main/tests"><img src="https://img.shields.io/badge/Tests-3283-brightgreen" alt="Tests: 3283"></a>
  <a href="https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/roadmap.md#versions"><img src="https://img.shields.io/badge/Light_editor-beta-orange" alt="Light editor: beta"></a>
  <a href="https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/about/plans.md"><img src="https://img.shields.io/badge/IDE-pre--alpha-orange" alt="IDE: pre-alpha"></a>
  <a href="https://hub.xerj.org/contributors/adamjeremy-sk"><img src="https://hub.xerj.org/contributors/adamjeremy-sk/badge.svg" alt="XERJ Corpus Hub contributor"></a>
</p>

---

<p align="center">
  <picture><source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/adamjeremy-sk/Vermilion-Editor/main/res/github/vermilion-dark.png"><img src="https://raw.githubusercontent.com/adamjeremy-sk/Vermilion-Editor/main/res/github/vermilion-light.png" width="800" alt="Vermilion Editor: the main window with a C++ file, and the Compare window showing two versions of it side by side with the changed and added lines coloured"></picture>
  <br><em>The editor with a C++ file open, and the Compare window on two versions of it.</em>
</p>

## Why Vermilion
Vermilion is three separate programs over one code base and one version number, each installed on its own: the light
editor `vermilion`, available now, the IDE `vermilion-ide`, from version 0.2.0, and the model monitor `ctxmon`, from 0.4.0.
- **Starts in about 0.2 seconds:** a native text and source-code editor written in C++17 directly on GTK 4 and
  GtkSourceView 5.
- **Small and light:** the program is about 1 MB and its download under 500 kB, and with three files open it needs only
  about 20 MB of memory beyond what an empty GTK 4 window takes.
- **Your files come first:** a save replaces the old file only once it is complete and is then read back to check it,
  and after a crash every edited document is offered back.
- **Encrypted projects, coming in the IDE's 0.2.0:** a project in a container of its own, named by random digits,
  encrypted with AES-256 and locked when you close it, leave it idle or put the computer to sleep.
- **Side-by-side compare:** a document beside its file on disk, or two files with `vermilion --diff`, and F3 moves
  between the differences.

The [features](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/features.md) are listed in brief, and
the [user manual](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/manual/index.md) describes each in
full and opens inside the program under Help → Index (F1), with a search of its own.

## What it isn't
- **Not a web app:** it contains no Electron, no browser engine and no language binding, since it calls the C interfaces
  of GTK 4 and GLib directly.
- **Not cross-platform:** it runs on Linux alone, under Wayland or X11, and its interface is available in English only.
- **Not a platform:** no plugin system or extension store is planned, and its appearance is one classic style, in a
  light or a dark palette.
- **Not a cloud client:** it sends no telemetry and requires no account, and the planned Agent tab hosts a coding agent
  such as OpenCode or Vermilion's own, which can run on a local llama.cpp server.
- **Not an IDE:** the light editor stays an editor of text and code, while projects, a file explorer, a build, code
  intelligence, an AI agent tab and a debugger belong to the IDE, which from 0.2.0 runs beside it, not in its place.

The [pages about the project](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/about/index.md) compare it
with six other editors and cover its plans, files and building, while the
[changelog](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/CHANGELOG.md) records every version.

## Installing
On Ubuntu 24.04, 26.04 or 26.10, the PPA installs Vermilion and then delivers every later version together with the
rest of your updates:

```bash
sudo add-apt-repository ppa:adamjeremy-sk/vermilion
sudo apt install vermilion
```

On other systems, download the `.tar.gz` file of a
[GitHub release](https://github.com/adamjeremy-sk/Vermilion-Editor/releases), extract it, and run the installer in the
extracted folder, which checks that Vermilion runs on your system and copies it into your home folder without a
password:

```bash
./install.sh
```

Optionally, after either installation, the first of these commands makes Vermilion your default text editor, and the
second restores the programs you had chosen before:

```bash
vermilion --make-default
vermilion --revert-default
```

The manual's topic
[Installing and updating](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/manual/installing-and-updating.md)
gives more detail, including the `.deb` file and removing Vermilion.

## Building
```bash
sudo apt install git build-essential cmake pkg-config libgtk-4-dev libgtksourceview-5-dev libjson-glib-dev \
  libsoup-3.0-dev libvte-2.91-gtk4-dev libexpat1-dev libgtest-dev librsvg2-bin clang-format \
  desktop-file-utils appstream cryptsetup-bin libenchant-2-dev hunspell-en-us
git clone https://github.com/adamjeremy-sk/Vermilion-Editor.git
cd Vermilion-Editor
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

These commands build, test and install Vermilion on Ubuntu 24.04, the reference system, and the
[Building](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/about/building.md) page describes the repository checks
of the test run, the continuous integration on three Ubuntu releases, removing an installation, and the logging switches.

## Feedback and contributions
Bug reports and feature requests are welcome as [GitHub issues](https://github.com/adamjeremy-sk/Vermilion-Editor/issues/new/choose), questions in
[Discussions](https://github.com/adamjeremy-sk/Vermilion-Editor/discussions), and a security problem goes through private reporting, as the
[security policy](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/SECURITY.md) describes. From the v0.1.0 release onwards the light editor also accepts
outside code contributions on the terms of [CONTRIBUTING.md](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/CONTRIBUTING.md), while
[GOVERNANCE.md](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/GOVERNANCE.md) explains how decisions are made and the
[code of conduct](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/CODE_OF_CONDUCT.md) applies to every conversation.

## Licence
Vermilion Editor is free software under the GNU General Public License, version 3 or (at your option) any later
version (GPL-3.0-or-later), whose text is in [`LICENSE`](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/LICENSE).

Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
