<!--
SPDX-License-Identifier: GPL-3.0-or-later
Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
-->
# Madder IDE

Madder is an IDE for Linux, built on [Vermilion Editor](https://github.com/adamjeremy-sk/Vermilion-Editor). It's written in C++17 on GTK 4.

It's in development, and there is nothing to install yet. For now it opens and edits files like the editor. Projects, encrypted projects, a coding agent, a debugger and a monitor for local models are being built on top.

## Building

On Ubuntu 24.04 or newer, install the packages listed in [`.github/workflows/ci.yml`](https://github.com/adamjeremy-sk/Madder-IDE/blob/main/.github/workflows/ci.yml), then:

```
cmake -S . -B build
cmake --build build -j "$(nproc)"
./build/src/apps/madder/madder
```

The folder `editor/` is a copy of Vermilion's own repository. Its bugs and changes belong there.

## Who makes it

Adam Hainstock decides what goes in and tries every change. Claude, an AI model made by Anthropic, writes the code.

## Licence

GPL-3.0-or-later.
