# Repository layout
Each top-level directory has one responsibility, and the code keeps a strict dependency direction: the core libraries never include GTK, and the user interface is layered on top of them. The [coding guidelines](../coding-guidelines.md) set out the rules behind this layout.

| Path | Holds |
|---|---|
| `src/core/` | Logic without GTK: documents, encodings, search, settings, crash recovery, the diff, the manual's parser, the default programs, and spell checking's word rules and word lists |
| `src/ui/` | The editor base, the static library `vermilion_editor`: the windows, tabs, search windows, Settings, Help and Compare, the spell checker over Enchant 2, with `gtkx/`, a small helper layer over GObject |
| `src/apps/vermilion/` | The program's thin `main()`, with its desktop entry, manual page, AppStream file and install rules |
| `po/` | The program's texts and their translations |
| `po/` | The program's texts for translators, `vermilion.pot`, and one `.po` file for each language |
| `tests/` | GoogleTest tests, one program per area, and `repository_checks.cmake`, which adds the repository's own checks |
| `tools/` | The repository checks that `ctest` runs, and the release scripts |
| `.github/` | CI and the release workflow, the issue forms and the pull request template |
| `debian/` | The Debian packaging |
| `res/vedt/`, `res/github/` | The artwork as SVG masters, and the README's images |
| `docs/` | The user manual (`manual/`), these pages (`about/`), the roadmap, the coding guidelines, the changelog, and the files on governance, security, conduct, contributions and authors |
| `REUSE.toml`, `LICENSES/` | Licence notes for files that cannot carry a header, and the licence texts |

The core holds every piece of logic that a test can verify without a display, which keeps the windows thin and lets most tests run on any machine, including a server without a screen.

Another program can be built on the editor: it adds this whole repository as a folder of its own, links `vermilion_editor`, and states its name, its folders and its rules when it starts (`src/core/editor_program.h`). The editor's own code knows no such program.
