# Roadmap: Vermilion Editor

What the editor has, what comes before 1.0.0, and how it was built.

The IDE that used to be planned here is a separate program since 0.9.0, in a repository and with versions of its own, and so are its projects, its debugger, its coding agent and the model monitor. It is built on this editor.

## Versions
| Version | Contents | State |
|---|---|---|
| 0.1.x | The editor from its first release: search and replace, settings, crash recovery, the Compare window, Open Recent, auto-indent, bracket matching and spell checking, as a `.deb` from a PPA and from GitHub, and as a `.tar.gz` | ☑ 0.1.0 to 0.1.8 |
| 0.9.x | A second look, typewriter mode, Merge, choices in the Compare window, printing, zoom and six more languages in 0.9.0; then fixes and the last additions below | Under way |
| 1.0.0~beta | Fixes only: nothing new goes in | ☐ |
| 1.0.0 | The editor, finished and tried | ☐ |

A release is a tag on `main` with the code as it stands, cut whenever something is worth shipping. No older release is kept up with fixes, so a fix comes in the next release.

## Before 1.0.0
| Work | State |
|---|---|
| A word count | ☐ |
| Single files encrypted with a password | ☐ designed |
| Packages for more Linux systems, such as Debian, Fedora, openSUSE and Arch Linux | ☐ |
| A header or a licence note for every file (REUSE), checked by CI | ☐ |
| The translations read by native speakers | ☐ [your help is welcome](CONTRIBUTING.md) |

Not planned: several cursors, a split view, plugins, remote files over SSH and a list of projects. A contributor may build one of them through an accepted issue ([CONTRIBUTING.md](CONTRIBUTING.md)).

## How it was built
Each row is one gate, a piece of work with a check at its end. Its size goes by the lines it changed in the code, tests and tools: tiny is under 300, small up to 1,000, medium up to 2,500, large up to 5,000, very large up to 8,000, huge up to 12,000. Work after 0.1.0 is in the [changelog](CHANGELOG.md).

### M0: Reset and foundation
**Status**: ☑ 2026/11/07

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M0.1 | Reset the tree: one `git rm -r` of everything except the kept files; GPL-3 `LICENSE`; remove the `upstream` remote; commit docs | `git ls-files` shows only the kept files; tree clean | Tiny | ☑ 2026/11/05 |
| M0.2 | CMake skeleton: top level, `src/core`, `src/agent`, `src/ui`, `tests`, GoogleTest target, `.clang-format`, `.gitignore`, a `GtkApplication` window with the application ID | Configures and builds; empty window opens; `ctest` runs one trivial test | Tiny | ☑ 2026/11/05 |
| M0.3 | Fix target linkage (`-fno-exceptions` must not reach the tests); `src/ui/gtkx` library with `ObjectPtr` and string helpers, tested without a display | Compiles; `vermilion_gtkx_tests` pass; compile commands show tests without `-fno-exceptions` | Small | ☑ 2026/11/05 |
| M0.4 | `gtkx` signal connections by lambda (RAII disconnect) | Tests with `GListStore` and `GSimpleAction` pass | Small | ☑ 2026/11/05 |
| M0.5a | `Error` and `Result<T>` types in core (`Status` = `Result<Unit>`), tested incl. death tests for misuse | Tests pass; header compiles under `-fno-exceptions` | Tiny | ☑ 2026/11/05 |
| M0.5b1 | `redact_secrets` (on a `std::string_view`) in core: masks API keys, bearer tokens and secret-named fields (pure text, no GLib) | Tests pass; header and source compile under `-fno-exceptions` | Small | ☑ 2026/11/05 |
| M0.5b2 | Log layer over GLib `g_log` (domain `vermilion`), every message passed through `redact_secrets`; links GLib into core. A thin layer is allowed because it adds redaction (wrapper rule) | Tests capture messages with a log handler; no secrets in log output | Tiny | ☑ 2026/11/06 |
| M0.5d1 | Debt clearing (runs before M0.5c; no carried debt): `gtkx` internals into `detail`, `SignalConnection` doc comment, `ObjectPtr` assignment tests, disconnect inside a handler test, `main.cpp` on `gtkx::connect`, purpose comments in `src/ui` and the gtkx tests | Tests pass (58); window still opens | Tiny | ☑ 2026/11/06 |
| M0.5d2 | Debt clearing (runs before M0.5c): `result.h` `<utility>` and the `&`/`const&` abort death tests; `redact.cpp` stops at `\v`/`\f` and the four untested paths; purpose comments in `src/core`, `src/agent` and their tests | Tests pass (65) | Tiny | ☑ 2026/11/06 |
| M0.5d3 | One-time `clang-format -i` pass over every `.cpp` and `.h` in `src` and `tests` with the committed `.clang-format`; no other change | `clang-format --dry-run --Werror` is clean; tests pass | Tiny | ☑ 2026/11/06 |
| M0.5c1 | Check script `tools/check_sources.sh` as ctest `SourceCheck.Repo`: SPDX header and purpose comment on every source file; file-size report (review above 300 lines, fail above 500; tests and data 500 and 800); `evidence/` in `.gitignore` | No file lacks a header or purpose comment; 66 tests pass | Tiny | ☑ 2026/11/07 |
| M0.5c2 | Format check `tools/check_format.sh` as ctest `Format.Check`: `clang-format --dry-run --Werror` on every `.cpp` and `.h` in `src` and `tests` (clang-format 18.1.3 on Adam's machine); skipped, not failed, when clang-format is missing | 67 tests pass | Tiny | ☑ 2026/11/07 |

### M2: Editor (v0.1.0, the first release: the light editor)
**Status**: ☑ 2026/12/08, closed by its review and the v0.1.0 tag

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M2.0 | Two spikes: a 50 MB file in GtkSourceView, and the look | Numbers recorded | Medium | ☑ 2026/11/10 |
| M2.1 | Main window: menu bar, tabs, status bar, shared `GAction`s | Opens and closes tabs | Medium | ☑ 2026/11/11 |
| M2.1c | Application icons: both SVGs rendered to PNG at every build | Icon above the name in About; small icon in the title bar | Tiny | ☑ 2026/11/11 |
| M2.1d | Continuous integration on GitHub Actions | The first run on GitHub is green | Tiny | ☑ 2026/11/11 |
| M2.2 | Open and save, encodings, line endings | Core tests for the scanner, formats, document list and messages | Large | ☑ 2026/11/11 |
| M2.2b | Help → Index: the manual in a read-only window | Every topic opens and reads correctly; renderer, history and manual tests | Medium | ☑ 2026/11/11 |
| M2.2c | Crash recovery | A killed editor offers the unsaved text at the next start; core tests | Very large | ☑ 2026/11/12 |
| M2.3 | Search, replace (regex), go to line; the Search menu | Core tests for the search options and the replacement rules | Huge | ☑ 2026/11/17 |
| M2.4 | File monitor and the external-change policy (the banner's Show diff button joined with the diff view, M2.6) | Edit on disk reloads a clean buffer; dirty buffer shows the banner | Very large | ☑ 2026/11/18 |
| M2.4b | Files from the command line: `vermilion file1 file2 ...`, a terminal question for missing files, the open queue, the manual topic Command-line options | Core tests for the argument sorting, the queue and the question machine | Medium | ☑ 2026/11/19 |
| M2.5 | Settings window and key file: colour mode, schemes, editor font, tab width; the Tools menu | Settings persist | Very large | ☑ 2026/11/21 |
| M2.5b | Help window with a contents tree and a search tab | Core tests for the page search and the history | Huge | ☑ 2026/11/25 |
| M2.6 | Diff engine and the Compare window: Compare with Disk (Ctrl+D), Show diff, the recovery Compare, `--diff`, folds, Find | Tests incl. edge cases (applying a diff to A gives B) | Giant | ☑ 2026/12/01 |
| M2.7 | The start of the window and its tabs: the start size from Settings, fitted to the screens, or maximized; reopening the file tabs of the last quit; the last tab closed leaves the window open | Starts as Settings says; the tabs come back | Large | ☑ 2026/12/03 |
| M2.7b | *Not used*: the light program's number until 2026-12-02 (then M2.11, and M2.9 since 2026-12-04) | | | |
| M2.7c | File → Open Recent: the last six files opened, newest first, kept in `state.ini`; Clear Recent | Opens a recent file; Save As puts the new name on top; a gone file is named and leaves the list | Medium | ☑ 2026/12/03 |
| M2.7d | Our own 64-bit file hash (`vh64`) in place of the vendored xxHash, behind the same functions; `third_party/` and its licence text deleted | Pinned values; one-byte changes and block splits; `reuse lint`: no unused or missing licence | Tiny | ☑ 2026/12/03 |
| M2.8 | Auto-indent and bracket matching (Editor tab check boxes); the Settings window in two columns, controls as tall as a drop-down, short labels (amendments) | A new line keeps the indentation of the line above; brackets are shaded only when the box is ticked | Medium | ☑ 2026/12/03 |
| M2.9 | The light program `vermilion`: the library `vermilion_editor`, the program in `src/apps/vermilion/`, its desktop entry, install rules and timing lines | Opens text files from the file manager; the link check passes | Medium | ☑ 2026/12/06 |
| M2.9b | Packaging: the source package, PPA and CI for 24.04, 26.04, 26.10, the release workflow, the `.tar.gz` with `install.sh`, `vermilion --make-default` | The PPA builds; a tag drafts the GitHub release. **◆ DOGFOOD 1: `vermilion`, from the PPA, replaces gedit and Mousepad on Adam's system** | Large | ☑ 2026/12/07 |
| M2.10 | README and pages for visitors: `docs/about/` takes what the README cuts, one home per fact; the README a front page of at most 120 lines | The pages are in `docs/about/`; `wc -l README.md` is 120 or less | Tiny | ☑ 2026/12/07 |
| M2.11 | Governance, security reporting and contributions: the community files, `CONTRIBUTING.md` with its pages, sign-off and header checks, issue forms, GitHub settings | A security report can be filed privately; the README links the files | Small | ☑ 2026/12/07 |
