<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk) -->
# Coding guidelines

These rules bind every change to Vermilion Editor, whoever writes it, and the maintainer's review, the tests and the repository checks enforce them before anything is merged.

## Language and libraries
- The code is C++17 on the plain C interfaces of GTK 4, GLib and GtkSourceView 5, with no gtkmm, libadwaita, language bindings or vendor SDKs, and every new dependency needs the maintainer's approval.
- Nothing exists only to wrap another interface, so the code calls a library through its C functions, runs a tool as a subprocess and speaks a server's protocol directly.

## Errors and memory
- Project code throws no C++ exceptions, since one that escapes through a GTK callback is undefined behaviour, so a function that can fail returns `std::optional` or a result type, with `GError` at the GTK boundary.
- Resources are owned through RAII, which means that raw `new`, `delete` and `g_free` calls appear only inside the small helper layer in `src/ui/gtkx/`.

## Layers
- `src/core`, `src/project`, `src/agent` and `src/ctxmon/core` never include GTK, Gdk, Pango, GtkSourceView or VTE headers, which keeps their logic testable without a display, although GLib, GIO and json-glib are allowed there, and expat in `src/project`, which only the IDE links.
- The guard, `src/apps/vermilion-guard`, includes none of these headers either, since it runs without a window from the start of the computer; it alone includes X11 and Wayland headers, and `LinkCheck.Guard` checks what it links.
- The interface lives in `src/ui` and `src/ctxmon/ui`, each program's `main()` lives in `src/apps/<program>/` beside its desktop entry and install rules, and a window only assembles its panels.

## Text, paths and threads
- Text is UTF-8 inside the program, and a file's encoding and line endings are converted only at the file boundary, where they are stated explicitly and never guessed.
- Paths go through `std::filesystem` or GIO rather than separators joined by hand, settings and data go to their XDG locations, and nothing is ever written beside the executable.
- The GTK main loop is never blocked, so long work runs on a worker thread, only the main thread touches widgets, and regular expressions use GLib's `GRegex` instead of `std::regex`, which throws.
- A file in a project's `.vermilion/` folder is read and written only through `ProjectFolder`, which follows no link, and a place in a project is judged by where it really leads, so that nothing planted in a project reaches a file outside it.
- A file's time is read only through `file_time_us()`, since an archive can give a file a time that overflows, and a path that a person names is looked at on a worker thread, since a network share that does not answer would otherwise freeze the window.
- Text from outside, such as a file name, passes through `terminal_text()` before it is printed on a terminal, and a file read at a start goes through `RegularFile` with a size limit, so that a name cannot send the terminal commands and a pipe or a huge file cannot stall the start.

## Agent safety
- Vermilion stores no API key, since the coding agent in the Agent tab keeps its own and its permission rules govern its tools, while Vermilion's MCP server answers only on the loopback address, only with the token generated at each start, and never modifies a file itself.

## Names and formats
- Functions, symbols, configuration keys, file formats, command names and widget identifiers keep their names whenever only the text shown to the user changes.
- A change to a configuration format, the project file, the MCP server's tools or the way Vermilion speaks to an agent is agreed in its issue, with the options set out, before any code is written.
- An element or attribute of a project file never changes its meaning, since a new meaning gets a new name, and every release that adds anything to one of these files raises the file's format version, so that an older Vermilion knows which parts it cannot read and leaves them alone.

## Files and functions
- Every file carries its licence information from the moment it is created, and a source file's purpose comment, after its copyright lines, states in one sentence what the file is for ([CONTRIBUTING.md](CONTRIBUTING.md#copyright-lines) gives the form).
- Each file has a single responsibility, so the project has no `utils`, `helpers`, `manager` or `common` files, and the interface keeps one widget or panel class per pair of files.
- A `.cpp` or `.h` file over 300 lines is reviewed, one over 500 is split before anything is added, tests and data tables have limits of 500 and 800, and a function over 50 lines is flagged. These limits are for the reviewer, so nobody shortens or splits code to meet one while writing a change: the maintainer decides what becomes of a file, and a split is a change of its own.
- The review at 300 lines splits nothing by rule: it asks whether the roadmap's coming gates will add to the file, naming them, and whether the file still does one job. A file that will grow is split along its jobs before it grows, and the part that stays gets a rule after its purpose comment saying what may be added to it; a file that will not grow stays as it is, with the reason written in the review.

## Formatting
- Every `.cpp` and `.h` file you create or change goes through `clang-format -i` with the repository's `.clang-format`, which also puts braces around the body of every `if`, `else`, `for` and `while`, and `Format.Check` fails otherwise.

## Build and tests
- Every change that adds code also adds its tests, and a test count that falls between two runs is treated as a defect.
- CMake links `vermilion_warnings` and `vermilion_noexc` as `PRIVATE`, since a `PUBLIC` link passes `-fno-exceptions` on to every dependent target, the tests included.
- GoogleTest compares C strings with `EXPECT_STREQ` or as `std::string`, because `EXPECT_EQ` on two `const char*` values compares their addresses instead of their text.
- Secrets, API keys, build output and personal IDE settings, such as `.idea/workspace.xml`, never go into git.

A change is ready to submit once these three commands configure, build and test the project without a failure:

```bash
cmake -S . -B build
cmake --build build
ctest --test-dir build -j 12 --output-on-failure
```
