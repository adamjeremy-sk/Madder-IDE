# Repository layout
Each top-level directory has one responsibility, and the code keeps a strict dependency direction: the core libraries never include GTK, and the user interface is layered on top of them. The [coding guidelines](../coding-guidelines.md) set out the rules behind this layout.

| Path | Holds |
|---|---|
| `src/core/` | Logic without GTK: documents, encodings, search, settings, crash recovery, the diff, the manual's parser, the default programs, and spell checking's word rules and word lists |
| `src/project/` | The IDE's project library, without GTK: the project files' XML, read with expat and checked against each file's list of what it may hold, the `.vermilion/` folder and its files, the project list, the order in which a project opens, switches and closes, the encrypted projects' containers, and the IDE's side of the guard |
| `src/ui/` | The editor base, the static library `vermilion_editor`: the windows, tabs, search windows, Settings, Help and Compare, the spell checker over Enchant 2, with `gtkx/`, a small helper layer over GObject |
| `src/apps/` | One folder per program, with its thin `main()`, desktop entry, manual page and install rules: `vermilion/`, `vermilion-ide/`, and `vermilion-guard/`, the service without GTK that locks encrypted projects; the packaging of the last two comes with the IDE's first release |
| `src/ctxmon/core/` | The model monitor's logic, without GTK |
| `src/ctxmon/ui/` | The monitor's cards and graphs (planned, M6) |
| `src/agent/` | The client that runs the Agent tab's coding agent, and Vermilion's MCP server (planned, M5) |
| `tests/` | GoogleTest tests, one program per area; `tests/ctxmon/` adds sample llama.cpp logs and responses, `tests/guard/` stand-ins for the desktop's services, and `tests/project/fuzz/` the two fuzz targets with their seeds |
| `tools/` | The repository checks that `ctest` runs, the release scripts, and the ctxmon oracle until M6.1 |
| `.github/` | CI and the release workflow, the issue forms and the pull request template |
| `debian/` | The Debian packaging of the light editor |
| `res/vedt/`, `res/github/` | The artwork as SVG masters, and the README's images |
| `docs/` | The user manual (`manual/`), these pages (`about/`), the roadmap, the coding guidelines, the changelog, and the files on governance, security, conduct, contributions and authors |
| `REUSE.toml`, `LICENSES/` | Licence notes for files that cannot carry a header, and the licence texts |

The core holds every piece of logic that a test can verify without a display, which keeps the windows thin and lets most tests run on any machine, including a server without a screen.
