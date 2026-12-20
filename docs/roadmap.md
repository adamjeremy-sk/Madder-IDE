# Roadmap: Vermilion Editor

The plan to 1.0.0, in milestones made of gates, each gate one row of work: ☑ marks a finished gate with its date, and ☐ a gate still to come.

## Progress

- **Sizes**: each gate is sized by its amount of work, a finished gate by the lines it changed in the code, tests and tools, and a coming gate by comparison with finished ones.

| Size | Tiny | Small | Medium | Large | Very large | Huge | Giant |
|---|---|---|---|---|---|---|---|
| Points | 1 | 2 | 3 | 5 | 8 | 10 | 14 |
| Lines changed, about | under 300 | 300 to 1,000 | 1,000 to 2,500 | 2,500 to 5,000 | 5,000 to 8,000 | 8,000 to 12,000 | over 12,000 |

- **Formula**: progress is the points of the finished gates divided by the points of all gates, shown as a bar of 20 cells of 5% each, with the bar and the percentage rounded down.
- **Shares** (452 points): M0 15 (3%) · M1 19 (4%) · M2 100 (22%) · M3 82 (18%) · M4 39 (9%) · M5 36 (8%) · M5b 50 (11%) · M6 41 (9%) · M7 26 (6%) · M8 34 (8%) · M9 10 (2%)
- **Now**: 164 of 452 points done (M0 15, M1 19, M2 100, M3 30), 36.3%, shown as 36%.

**Progress**: `███████░░░░░░░░░░░░░` 36% of the work to 1.0 · M0, M1 and M2 (Editor, v0.1.0) done; M3 under way

## Versions
| Version | Contents | Milestones |
|---|---|---|
| 0.1.x | The light editor `vermilion` alone, 0.1.0 at the end of M2: the editor, search, settings, crash recovery, the diff view, start settings, Open Recent, auto-indent, bracket matching, spell checking (0.1.8), a short README and its pages; a `.deb` (PPA and GitHub) and a `.tar.gz`; the ctxmon logic built and tested (no window yet) | M0 to M2 |
| 0.2.x | The IDE `vermilion-ide`: projects, encrypted projects, the Panel and Explorer; build and run with gcc and clang problems; Find in Files; code intelligence through clangd, Format File and Go to File; Vermilion builds itself (DOGFOOD 2 and 3); the snap of both editors (M4.6); 0.2.0 at M3's end, with projects, encrypted projects, the Panel and Explorer | M3 and M4 |
| 0.3.x | The Agent tab, 0.3.0 at M5's end: outside coding agents through ACP (OpenCode first), an MCP server giving them the editor and editing through its tabs, sessions and slash commands; then Vermilion's own agent (M5b) | M5 and M5b |
| 0.4.x | ctxmon with the PC readings: the servers' cards and graphs, CPU, GPUs, fans, memory and swap, the terminal, the standalone `ctxmon` and the ctxmon tab; all Python removed | M6 |
| 0.5.x | Debugger: gdb, with breakpoints and their conditions, stepping, the call stack and variables, threads and keyboard input | M7 |
| 0.6.x | Cost display, the New Project wizard, the gate framework, and code checks: build configurations with sanitizers, Run Tests, coverage, static checks, fuzz tests, `/review` and `/mutate` | M8 |
| 0.9.x | Packaging, documentation, notices | M9 |
| 1.0.0 | After 0.9.0, `1.0.0-beta.N` builds run as a beta for 8 weeks, then `1.0.0-stable` is released; from then on there are `-stable` and `-beta` branches | after M9 |

- **Versions**: Vermilion keeps to semantic versioning as it was used in the 2000s, so 1.0.0 means that the whole plan is built, and each row of the table is one minor number.
  A row's x.y.0 is tagged when its first milestone closes, and every release after it in the row, a further milestone or a round of fixes, takes the next patch number, with no alpha releases (Adam, 2026-12-11).
- **Releases**: a release is a tag on `main` with the code as it stands, cut whenever a gate adds something worth shipping or a bug is fixed; no older release is kept up with fixes, so a fix comes in the next release.
- **Release candidates**: each milestone ends with two release candidates, such as `0.2.0~rc1` and `0.2.0~rc2`, and each one gets a round of penetration testing, with its fixes made before the next.
  They go to a testing PPA and to GitHub as pre-releases, so the main PPA only ever gets a release (Adam, 2026-12-12).
- **Dogfooding (◆)**: six gates mark where Adam starts building Vermilion with Vermilion, as the light editor from the PPA replaces gedit and Mousepad at M2.9b, Vermilion builds itself at M4.3 and becomes the primary editor of its own repository at M4.5.
  At M5.6 OpenCode in the Agent tab is tried against local llama.cpp, while OpenCode in a terminal stays primary until Adam judges the tab good enough, at M5b.9 Vermilion's own agent is tried the same way, and at M7.7 Adam debugs Vermilion with its own debugger.
- **ctxmon**: its logic came first (M1), ported from its Python original, which stays the tests' oracle until M6.1 removes every Python file, and M6 adds its window and the PC readings.

## M0: Reset and foundation
**Status**: ☑ 2026/11/07 · Size: 15 points, 3% of the work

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

## M1: Model monitor logic (core, tests from the Python oracle)
**Status**: ☑ 2026/11/10 · Size: 19 points, 4% of the work

Revised at the M0 review (2026-11-07), M1 holds pure logic only, in `src/ctxmon/core` with GLib, `GRegex` and json-glib but no GTK, and its tests in `tests/ctxmon/`; its functions take text, JSON strings or a directory root, without HTTP, threads or polling (M6.4), and the expected values come from the frozen Python original through the oracle script.

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M1.0 | Scaffold `src/ctxmon/core` (library `vermilion_ctxmon_core`) and `tests/ctxmon` (`vermilion_ctxmon_tests`); `tools/ctxmon_oracle.py` runs the Python original and writes expected values as JSON to `tests/ctxmon/fixtures/expected/`; first port `fmt_duration`. Each later gate adds its own fixtures and one oracle generator | Builds; oracle output committed; 69 tests pass | Tiny | ☑ 2026/11/07 |
| M1.1 | Token lines: `TOKEN_RE` kinds final/prompt/past, last match wins, session floor and truncation (`last_tokens` on text plus offsets) | Tests match the oracle | Small | ☑ 2026/11/07 |
| M1.2 | Timing lines (`GEN_RE` with the lookbehind, `PROMPT_RE`), `last_speeds`, `parse_requests` (pairing prompt, generation and the context line after) | Same | Small | ☑ 2026/11/07 |
| M1.3 | `/slots` and `/props` parsing on JSON strings (n_ctx, is_processing, n_decoded in both `next_token` shapes; model alias, else file name; `/v1/models` fallback) | Same, on captured JSON | Small | ☑ 2026/11/08 |
| M1.4a | `live_speed`, `ServerState` without warnings (histories and pruning, requests, exact versus estimated tokens); the oracle scripts the snapshot sequences | Same; 87 tests | Medium | ☑ 2026/11/08 |
| M1.4b | `ServerState` warnings: levels 80% and 95% with hysteresis, the first-update rule, time-to-full alert; `down` resets the warning state; `ServerState::update` split into helpers | Same, alerts and level in the scripted sequences | Small | ☑ 2026/11/08 |
| M1.5 | Graph geometry: `graph_segments`, `nice_max`, `graph_span` | Same | Small | ☑ 2026/11/08 |
| M1.6 | VRAM readers: AMD sysfs under an injected root, `nvidia-smi` output parsing | Tests on fake sysfs trees and sample output | Small | ☑ 2026/11/08 |
| M1.7a | Split from M1.7 (gate size). Time-to-full estimate removed (`eta`, its alert, `kEtaWarnSeconds`; oracle and `server_state.json` regenerated, 20 scenarios); three `live_speed` hand tests | 103 tests passing | Tiny | ☑ 2026/11/10 |
| M1.7b | Split again (gate size). `server_api`: bodies over 1 MiB and nesting deeper than 32 levels count as not JSON (json-glib 1.8.0 crashes on 100,000 levels); negative `n_ctx` or `n_decoded` count as missing; six hand tests | 109 tests passing | Tiny | ☑ 2026/11/10 |
| M1.7c | `vram` `read_file` reads only ordinary files of at most 64 bytes, found by reading (sysfs reports 4096 for every file); anything else counts as missing; four `vram` tests on a temporary tree; two `log_tokens` and two `timing` tests (1 MB lines, huge numbers) | 117 tests passing | Tiny | ☑ 2026/11/10 |

## M2: Editor (v0.1.0, the first release: the light editor)
**Status**: ☑ 2026/12/08, closed by its review and the v0.1.0 tag · Size: 100 points, 22% of the work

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

## M3: Projects, the Panel and Explorer (v0.2.0)
**Status**: ☐ · Size: 82 points, 18% of the work

- The design, decided on 2026-12-08, replaced the directory sidebar planned on 2026-11-05.

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M3.0 | Split `main_window.cpp` and `document_tabs.cpp`; then the `vermilion-ide` executable: a thin `main` over the editor base, application ID `io.github.adamjeremy_sk.VermilionIde`, recovery folder `ide`, a `--help` without the default-program options, the empty window at every start | Both files below the review mark, behaviour unchanged; the IDE starts empty | Medium | ☑ 2026/12/13 |
| M3.1 | XML in core: expat reads into a document tree of our own that keeps comments and unknown elements, our writer, limits on size and depth; `libexpat1-dev` in CMake, CI and `debian/control` | Round-trip and hostile-file tests pass; `LinkCheck.Vermilion` fails if the light editor links expat | Large | ☑ 2026/12/14 |
| M3.2 | Projects in core: `project.vpf`, `user.vpf`, `.vermilion/.gitignore`, the project list in `state.ini`, read-only folders, and the open, close and switch sequence | Tests for every path through the sequence | Very large | ☑ 2026/12/15 |
| M3.2b | Encrypted projects in core: a project made as encrypted lives in a LUKS2 container file named by eight random digits, so that its name shows nowhere outside it; AES-256 with argon2id, a password of at least 15 characters and a recovery key; the container's header checked before and after every opening; its space reserved, filled with random data and grown on request | Opens, locks and grows; tests for every check of the header; a regular project is unchanged | Giant | ☑ 2026/12/20 |
| M3.2c | The guard: a service of the person's session that locks an encrypted project after 5 minutes without input (1 to 60), at sleep, when the IDE crashes and at the next login after a crash of the desktop, and clears what other programs leave behind, such as thumbnails | Each way of locking is tested, crashes included | Large | ☐ |
| M3.2d | The attach helper: a small program running as root beside the guard, which attaches a checked encrypted project on Ubuntu releases whose udisks would otherwise ask for an administrator's password at every opening | Its own review and round of attacks pass | Medium | ☐ |
| M3.3 | Project commands: the new File menu in both programs, New Project…, New Project from Folder…, the Projects window, Recent Projects, Close Project, Save Project, the Project tabs setting | The menus and the Projects window work, and a project's tabs come back | Large | ☐ |
| M3.3b | Security keys: a FIDO2 key such as a YubiKey as a second factor beside an encrypted project's password, built against an emulated key and released only after a test with a real one | The key is needed to open the project; the tests with the emulated key pass | Medium | ☐ |
| M3.4 | The command line: `--open-project` (`-o`), `--new-project` (`-n`), both together, a bare folder refused, a running IDE switching project | Tests of the options and messages | Small | ☐ |
| M3.5 | The Panel: the frame, four positions with the restart popup and Restart Now, sizes with Use current size, View → Panel (Ctrl+J), Switch Focus (F6), the Focus items and their setting | Each position, a restart in place and the keys work | Large | ☐ |
| M3.6 | Explorer's tree: folders read as they open, the order, bold folders ending in `/`, names cut in the middle, hidden files by context, the top setting, `../`, View External, opening files | Tests in core for the order and the rules | Large | ☐ |
| M3.7 | Explorer staying current: the folder monitor, Refresh, Sync (Ctrl+Shift+L) and Follow the active tab, Collapse All, expanded folders kept in `user.vpf`, mounted drives shown | The tree follows outside changes, a drive being mounted included | Medium | ☐ |
| M3.8 | Row commands: the right-click menu, New File…, New Folder…, Rename in place (F2), Copy Path, Open in File Manager; the rules outside a project and in read-only folders | Tests in core for the rules | Medium | ☐ |
| M3.9 | Copy or Move…: the window, the drag that opens it, our own walk for folders and other disks with progress and Cancel | Tests of the walk, with Cancel and failures halfway | Large | ☐ |
| M3.10 | Flush: Delete moves an item into `.vermilion/flush/`, Flushed Items…, the list shown when a project closes | Tests of the flush folder and its record | Large | ☐ |
| M3.11 | Export Project… and Import Project…: a `.tar.gz` through the system's `tar`, the list of secret-looking names, safe unpacking, only `project.vpf` kept of `.vermilion/` | Tests with hostile archives | Large | ☐ |
| M3.12 | The IDE's packages, for the PPA and for each other platform the light editor ships on; two release candidates, each tested by a round of penetration testing; review of M3 and the v0.2.0 tag | v0.2.0, with `vermilion-ide`, is on the PPA and on those platforms | Medium | ☐ |

## M4: Build and code intelligence (0.2.x)
**Status**: ☐ · Size: 39 points, 9% of the work

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M4.1 | Build Settings…: the build command, run command and working folder in `project.vpf`, CMake's commands offered for a CMake project | Tests in core for the fields | Medium | ☐ |
| M4.2 | *Not used* from 2026-12-09: the detection presets, parked | | | |
| M4.3 | Build (F7), Run (Ctrl+F5) and Stop on `GSubprocess`, the changed tabs saved first, the output in the Build tab of the Panel; no toolbar | Builds Vermilion itself. **◆ DOGFOOD 2: Vermilion edits and builds its own source** | Large | ☐ |
| M4.4 | Problems from gcc and clang: links in the output, Next and Previous Problem, the counts on the status bar | Tests on sample compiler output, Ninja's relative paths included | Medium | ☐ |
| M4.4b | The Search tab: Find in Files (Ctrl+Shift+F) on a worker thread, its results in the clickable list of M4.4; the Search menu becomes the tab's menu | Tests in core for the search | Medium | ☐ |
| M4.4c | Two tab groups in the Panel: Move to Other Group, tabs dragged between the groups, Use current layout in Settings | Both groups work, and their layout comes back at the next start | Medium | ☐ |
| M4.4d | Format File with clang-format: one undo step, the project's `.clang-format`, Format on save (off by default) | A formatted file is undone in one step | Small | ☐ |
| M4.4e | Go to File: part of a name, the project's matching files, Enter opens one | Tests in core for the matching | Small | ☐ |
| M4.4f | Spike: clangd over LSP on Vermilion's own source, each feature, each session recorded | Each feature works, or the gaps are named | Small | ☐ |
| M4.4g | The LSP client in core: clangd's process, the Content-Length framing (reused by M7.2), requests and notifications | Tests on the sessions recorded in M4.4f | Large | ☐ |
| M4.4h | Errors as you type: underlines, gutter marks, the message on hover | Errors appear and clear as the text changes | Medium | ☐ |
| M4.4i | Completion through GtkSourceView's completion, as you type and on Ctrl+Space | Members and names complete | Medium | ☐ |
| M4.4j | Go to Definition (F12), Find References (Shift+F12) in the Search tab's list, information on hover | A name can be followed across files | Medium | ☐ |
| M4.5 | Review of M4 and its 0.2 release | The release is on the PPA. **◆ DOGFOOD 3: Vermilion, with code intelligence, is Adam's primary editor for this repo** | Tiny | ☐ |
| M4.6 | The snap: one `vermilion` snap holding both editors, with classic confinement requested as an IDE | It installs from the Snap Store and opens files anywhere | Tiny | ☐ |

## M5: The Agent tab (v0.3.0)
**Status**: ☐ · Size: 36 points, 8% of the work

- Vermilion hosts an outside coding agent through ACP, OpenCode first, and gives agents the editor through an MCP server of its own, whose tools also edit from M5.8, so that an agent's changes wait in the tabs as unsaved edits until someone reviews and saves them.

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M5.1 | Spike: OpenCode over ACP, every feature the tab needs, with an MCP server entry, each session recorded | Each feature works, or the gaps are named | Small | ☐ |
| M5.2 | The ACP client in core: the agent's process, JSON-RPC, sessions, prompts, updates, permissions, Stop | Tests on the sessions recorded in M5.1 | Large | ☐ |
| M5.3 | The MCP server: loopback HTTP over libsoup, a token made at each start, the address file, the tool registry | Tests with a scripted client, a wrong token included | Large | ☐ |
| M5.4 | The MCP tools: open tabs, a tab's unsaved text, the active file and selection, open at a line, the Problems list | Tests per tool; OpenCode lists and calls them | Medium | ☐ |
| M5.5 | The Agent tab: the conversation streamed, the reasoning collapsed, Processing, Stop, Copy | A conversation with OpenCode runs in the tab | Large | ☐ |
| M5.6 | Tool calls and permissions: tool rows, permission answers, diffs in the diff view, the agent's modes and model | Edits can be approved and rejected. **◆ DOGFOOD 4: OpenCode in the Agent tab, against local llama.cpp, on small tasks** | Large | ☐ |
| M5.7 | Agent settings (the command, the missing-agent message) and the editor commands `/clear`, `/copy`, `/history` | The agent can be changed and a session reopened | Medium | ☐ |
| M5.8 | The MCP tools that edit: insert or replace text in a tab, kept there as an unsaved edit | Tests per tool, a tab with unsaved changes of its own included | Large | ☐ |
| M5.9 | OpenCode through the tabs: started with its own write and edit tools denied, so every change it makes waits in a tab for review | An OpenCode session changes files only through the tabs | Medium | ☐ |

## M5b: Vermilion's own agent (0.3.x)¹
**Status**: ☐ · Size: 50 points, 11% of the work

- Our own coding agent works in the Agent tab beside OpenCode, as an ACP agent in a separate process that talks to llama.cpp through its OpenAI-compatible interface, reaches the editor through Vermilion's MCP server and edits only through the tabs, so every change waits for review.
- The gates below are a preliminary sketch, and their division and sizes are settled at M5b's plan, once OpenCode working through the tabs has shown which tools matter.

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M5b.1 | Spike: Qwen through llama.cpp's OpenAI-compatible API (streaming, usage, tool calls) and a bare ACP agent that the Agent tab runs | Each question answered, the sessions recorded | Small | ☐ |
| M5b.2 | The agent's process and its ACP side: sessions, prompts, updates, permission requests, Stop; the model connection and its settings, keys only as `env:NAME` | Tests with a scripted client and a scripted model | Large | ☐ |
| M5b.3 | The loop: turns and tool calls, limits on tool output, a stop for a repeated call, OpenCode's prompts with its MIT notice, `AGENTS.md` read into the prompt | Tests on the recorded sessions | Large | ☐ |
| M5b.4 | The permission engine: presets, rules with path patterns, hard guards (never `sudo`, `pkexec`, `su` or `doas`, never its own rules or a key) | Tests for each rule and guard | Large | ☐ |
| M5b.5 | The read tools, through Vermilion's MCP server: files and folders, search over the tabs' unsaved text, the editor's state, git read-only | Tests per tool | Large | ☐ |
| M5b.6 | The edit tools, through the tabs: replace text with OpenCode's matching strategies, ported with their notices; create, delete, rename and save | Tests per tool and per strategy | Large | ☐ |
| M5b.7 | The build tools: build, run tests and format, an always-ask command, and the build's problems sent back after each edit | Tests with a sample build | Large | ☐ |
| M5b.8 | Change sets in core: a snapshot before each turn's first edit of a file, the whole turn reverted, a single hunk reverted or kept | Tests on the edge cases: adjacent hunks, CRLF, the end of a file | Large | ☐ |
| M5b.9 | The pending-changes bar (Review, Accept all, Revert all), with the review in the diff view | A turn's changes are reviewed and reverted. **◆ DOGFOOD 4b: our own agent in the Agent tab, against local llama.cpp, on small tasks** | Large | ☐ |
| M5b.10 | Plan mode, a todo list for work in several steps, and command files in Markdown | Each works in a session | Medium | ☐ |
| M5b.11 | The agent's settings, the request log, the privacy indicator (local, network or remote) and the chat archive | A session reopens from the archive | Large | ☐ |

¹ Our own agent was moved past 1.0 on 2026-12-09, when the Agent tab was planned around outside agents. It returned on 2026-12-11, because the agent we want reads the unsaved text of the tabs and edits there instead of on disk, which an outside agent does only as far as its own design allows.

## M6: ctxmon with the PC readings (v0.4.0)
**Status**: ☐ · Size: 41 points, 9% of the work

- One monitor program, `ctxmon`, shows the llama.cpp servers and this PC (processor, every GPU, fans, memory and swap), as does the IDE's ctxmon tab, with the PC readings from a C sensor library that joins the repository at M6.2.

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M6.1 | Remove all Python: inline C++ case tables replace the oracle's JSON in the ctxmon tests; delete `ctxmon_gtk.py`, `tools/ctxmon_oracle.py` and the fixtures' `expected/`; `SourceCheck.Repo` fails on any tracked `.py` file | No `.py` file in `git ls-files`; same test count, all passing | Medium | ☐ |
| M6.2 | The sensor library (C) into `src/ctxmon/sensors/`: renamed, in Vermilion's format and checks, the import audited; the stronger GPU reader kept (`vram.*` goes); its tests in GoogleTest | Tests pass on the fake machines and the captures; the checks cover `.c` files | Very large | ☐ |
| M6.3 | Captures and `ctxmon --sensors`, `--capture`, `--load`; the root helper `ctxmon-swap-helper` with its polkit policy and install rules | Tests incl. the helper's argument checks; a subagent has reviewed the helper | Large | ☐ |
| M6.4 | Settings in `settings.ini` and the feeds: log tail with `GFile` async reads, `/slots` and `/props` with libsoup async, a poll timer per server, the sensors on a worker thread | Tests with a fake transport, a temp log and a fake machine; names fixed | Large | ☐ |
| M6.5 | The window's content in `src/ctxmon/ui` (design talk with Adam first): server cards and graphs, the PC sections with "Move swap to RAM" and swappiness, `GNotification` warnings, the terminal (VTE; first built here) | Behaves as designed | Huge | ☐ |
| M6.6 | Standalone `ctxmon` executable (application ID `io.github.adamjeremy_sk.Ctxmon`; own window, the same content, no editor; one command line for the servers and the sensors) | Runs without the editor; watches a real llama.cpp server and this PC | Medium | ☐ |
| M6.7 | ctxmon tab in the Panel of `vermilion-ide`, hosting the M6.5 content | Tab shows the same content as the standalone program | Small | ☐ |
| M6.8 | The Terminal tab in the Panel, with its menu, reusing the terminal built in M6.5; firm since M3's design (2026-12-08) | A shell runs in the tab | Medium | ☐ |
| M6.9 | ctxmon's packages, for the PPA and for each other platform the editors ship on; v0.4.0 review and tag: ctxmon in both forms with the PC readings, the terminal, all Python removed | The v0.4.0 tag; ctxmon installs on each platform | Small | ☐ |

## M7: Debugger (v0.5.0)
**Status**: ☐ · Size: 26 points, 6% of the work

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M7.1 | Spike: every feature of the minimal debugger over gdb's DAP on a C++ sample, each session recorded | Each feature works, or the fallback to GDB/MI is decided | Small | ☐ |
| M7.2 | The DAP client in core, its transport injected | Tests on the sessions recorded in M7.1 | Large | ☐ |
| M7.3 | Breakpoints: gutter dots kept by file in core, following edits, moved or hollow as gdb says, with conditions; the stop arrow | Tests in core for the breakpoints, their moves and their conditions | Large | ☐ |
| M7.4 | The Debug menu and run control: start, pause, stop, continue and the three steps, with their keys | A program can be stepped through with the keys | Medium | ☐ |
| M7.5 | The Debug tab: the call stack with frame selection, the variables tree, the output, the command line | A caller's variables show, and a typed gdb command runs | Large | ☐ |
| M7.6 | Keyboard input: Run in Terminal and Debug in Terminal run the program in a terminal of the Terminal tab (M6.8) | A program being debugged reads keyboard input | Medium | ☐ |
| M7.7 | Threads: the Debug tab lists the threads, a choice shows its stack | A program with two threads can be stepped through. **◆ DOGFOOD 5: Adam debugs Vermilion with its own debugger** | Medium | ☐ |

## M8: The wizard, the gate framework and code checks (v0.6.0)
**Status**: ☐ · Size: 34 points, 8% of the work

| Gate | Work | Done when | Size | Done |
|---|---|---|---|---|
| M8.1 | Cost display with user prices, from the usage the agent reports over ACP | Totals per conversation and session | Medium | ☐ |
| M8.2 | The New Project wizard's language, build preset and skeleton, its `PROJECT.md`, and linked subprojects (projects themselves arrive in M3) | The wizard writes `PROJECT.md` and a skeleton that builds | Very large | ☐ |
| M8.3 | `/gate` in the editor (the gate prompt from a template, shown with Copy) and `/audit` as an agent command file | `/gate` shows a copyable prompt; `/audit`, run in the Agent tab, gives a verdict | Medium | ☐ |
| M8.4 | Build configurations: Debug, Release (hardening flags) and Sanitize (AddressSanitizer, UBSan), each with its commands and build folder; CMake's offered with warnings on; a Warnings as errors box; the active one on the status bar | Tests in core for the configurations and the offered commands; Vermilion builds in each | Medium | ☐ |
| M8.5 | Run Tests: the active configuration's tests (ctest for CMake), built first, failures as problems, the counts on the status bar | Tests on sample ctest and GoogleTest output | Medium | ☐ |
| M8.6 | Sanitizer reports as problems: AddressSanitizer, UBSan and LeakSanitizer errors with their stack frames as links | Tests on sample reports | Small | ☐ |
| M8.7 | Coverage: the Coverage configuration (gcc), gcov's JSON read in core, covered and missed lines in the gutter, each file's share in the Build tab | Tests in core on sample gcov output | Large | ☐ |
| M8.8 | Static checks: the default `.clang-format` and `.clang-tidy`, Add Check Files, the wizard writing both; clangd's findings as you type | A finding of the default checks shows as you type | Small | ☐ |
| M8.9 | Fuzz tests: New Fuzz Test… writes a libFuzzer harness and a Fuzz configuration (clang); Run Fuzz for a set time; a crash as a problem, its input kept | A crash found by a fuzz run opens as a problem | Medium | ☐ |
| M8.10 | `/review` and `/mutate` as agent command files: the checklist in a new session; mutants in a temporary git worktree, the survivors listed | Both run on a change and report | Small | ☐ |

## M9: Release (v0.9.0, then 1.0.0)
**Status**: ☐ · Size: Huge (10 points, one gate), 2% of the work

- The three programs (`vermilion`, `vermilion-ide`, `ctxmon`) ship through the PPA and the GitHub release, with its `.deb` and its `.tar.gz` holding `install.sh`, as the light editor has since v0.1.0, and through the snap of M4.6, with Depends and Suggests tying the packages together.
- There is no AppImage.
- Each program also ships for the other Linux platforms whose libraries it can use, such as Debian, Fedora, RHEL, openSUSE, Arch Linux and NixOS, in their own package formats: the light editor in a release of its own, the IDE with v0.2.0 and ctxmon with v0.4.0. The rest of M9 is settled again when it is planned.
- The README and the pages in `docs/about/` are brought up to date, and a NOTICE lists third-party material once any is bundled.
- **REUSE certification**: every older file receives its header, or a `REUSE.toml` annotation where a fixture, image or other file cannot hold a comment, and `reuse lint` passes and joins CI, while files made after 2026-11-17 comply already.
- Each program has a manual page, as the light editor has had `vermilion.1`, written by hand, since M2.9b.
- The version tag, and the checklist of manual tests
- Then `1.0.0-beta.N` builds run for 8 weeks, preceded by the security model pinned on 2026-11-08, while a short SECURITY.md came earlier with M2.11, and `1.0.0-stable` follows, with `-stable` and `-beta` branches.

## Backlog (not scheduled)
Multi-cursor editing, a theme system, SSH, session restore beyond the file tabs that M2.7 reopens, and indexed search were considered and dropped from the first scope on 2026-11-05.
The MCP server, which lets outside agents use Vermilion's tools, moved into M5 on 2026-12-09, its editing tools and Vermilion's own agent joined the work to 1.0 on 2026-12-11, printing and git integration wait unscheduled, and a plugin system is open to a contributor through an accepted issue.
Spell checking left the backlog: gate LB-34 built it outside the milestones, and it shipped in 0.1.8 on 2026-12-20.
