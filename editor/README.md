<p align="center">
  <img src="https://raw.githubusercontent.com/adamjeremy-sk/Vermilion-Editor/main/res/vedt/vermilion-icon.svg" width="160" alt="Vermilion Editor icon">
</p>

<h1 align="center">Vermilion Editor</h1>

<p align="center"><em>A text editor with real menus, the way they used to be.</em></p>

<p align="center">
  <a href="https://github.com/adamjeremy-sk/Vermilion-Editor/actions/workflows/ci.yml"><img src="https://github.com/adamjeremy-sk/Vermilion-Editor/actions/workflows/ci.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="https://github.com/adamjeremy-sk/Vermilion-Editor/tree/main/tests"><img src="https://img.shields.io/badge/Tests-3095-brightgreen" alt="Tests: 3095"></a>
  <a href="https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/roadmap.md#versions"><img src="https://img.shields.io/badge/Stage-beta-orange" alt="Stage: beta"></a>
  <a href="https://hub.xerj.org/contributors/adamjeremy-sk"><img src="https://hub.xerj.org/contributors/adamjeremy-sk/badge.svg" alt="XERJ Corpus Hub contributor"></a>
</p>

---

<p align="center">
  <picture><source media="(prefers-color-scheme: dark)" srcset="https://raw.githubusercontent.com/adamjeremy-sk/Vermilion-Editor/main/res/github/vermilion-dark.png"><img src="https://raw.githubusercontent.com/adamjeremy-sk/Vermilion-Editor/main/res/github/vermilion-light.png" width="800" alt="Vermilion Editor: the main window with a C++ file, and the Compare window showing its file on disk beside the edited document with the changed and added lines coloured"></picture>
  <br><em>The editor with a C++ file open, and the Compare window with its unsaved changes.</em>
</p>

Vermilion is a small text and code editor for Linux. What it can do is in the menus, by name, where you'd look for it.

- **It hangs on to your work.** After a crash it offers back the text you hadn't saved. After a save it reads the file
  again, to make sure your words are really in it.
- **Something else changed your file? You choose what stays.** Both versions stand side by side, and you take the parts
  you want with a click. That helps when a script or a coding agent works on the same files as you.
- **It has four looks,** two flat and two classic, light and dark. Your desktop picks one, or you do.

[Features](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/features.md) has the rest in brief. The
[manual](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/manual/index.md) has it in full, and it's inside the program too: press F1.

## Is it for you?
You'll probably like it if you're on Linux, you like a menu bar and tabs, and you want one small editor for code, notes
and settings files.

Something else suits you better if you live by plugins (gedit and Mousepad have them), or if you want several cursors or
a split view (KWrite has both). And it's a beta: Adam uses it every day, and we fix what we find.

It's free software. There's no account, and it never reports on you.

## Installing
On Ubuntu 24.04, 26.04 or 26.10:

```bash
sudo add-apt-repository ppa:adamjeremy-sk/vermilion
sudo apt install vermilion
```

New versions then come with your other updates.

On another Linux, take the `.tar.gz` of the newest
[release](https://github.com/adamjeremy-sk/Vermilion-Editor/releases), unpack it, and run the installer inside. It checks
that Vermilion runs on your system, and it copies it into your home folder. It needs no password.

```bash
./install.sh
```

Do you want it to open your text files from now on? The first command does that. The second gives you your old choice
back.

```bash
vermilion --make-default
vermilion --revert-default
```

[Installing and updating](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/manual/installing-and-updating.md) tells more, also how to remove it.

## Who makes it
Adam Hainstock got annoyed enough with modern editors to want his own. He decides what goes in, and he tries it by hand.
The code and the tests are written by AI: Claude now, and until 0.9.0 Qwen, a model on his own computer, with it. The [blog](https://www.vermilioneditor.org/blog/) tells how
it goes, mistakes included.

## What's next
Version 1.0. Until then the editor gets fixes and a few small things, and the
[roadmap](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/roadmap.md) says which. We're also making an IDE on top of
this editor. It's a separate program in a repository of its own, so Vermilion stays small. The [changelog](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/CHANGELOG.md) has what's done.

## Building
```bash
sudo apt install git build-essential cmake pkg-config libgtk-4-dev libgtksourceview-5-dev \
  libenchant-2-dev hunspell-en-us libgtest-dev librsvg2-bin clang-format gettext locales \
  desktop-file-utils appstream
git clone https://github.com/adamjeremy-sk/Vermilion-Editor.git
cd Vermilion-Editor
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix ~/.local
```

This builds, tests and installs Vermilion on Ubuntu 24.04. [Building](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/about/building.md) explains what
the tests check.

## Tell us
If it isn't for you, [tell us what put you off](https://github.com/adamjeremy-sk/Vermilion-Editor/discussions). That helps
as much as a [bug report](https://github.com/adamjeremy-sk/Vermilion-Editor/issues/new/choose). Found a security hole?
Please report it [in private](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/SECURITY.md).

Code and translations are welcome too: [CONTRIBUTING.md](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/CONTRIBUTING.md)
has the terms, [GOVERNANCE.md](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/GOVERNANCE.md) says who decides, and
the [code of conduct](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/docs/CODE_OF_CONDUCT.md) is for everyone.

## Licence
Vermilion Editor is free software under the GNU General Public License, version 3 or (at your option) any later
version (GPL-3.0-or-later), whose text is in [`LICENSE`](https://github.com/adamjeremy-sk/Vermilion-Editor/blob/main/LICENSE).

Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
