# Building
The [README](../../README.md#building) gives the development packages and the commands for a build on Ubuntu 24.04, the reference system. This page describes what that build and its test run verify, what continuous integration runs on every push, how to install the program from the build directory, and the environment variables that control logging.

## What the test run checks
Besides the unit and display tests, `ctest` runs the repository checks, each a separate script in `tools/`:

| Check | What it checks |
|---|---|
| `SourceCheck.Repo` | The licence header, any contributors' copyright lines, the purpose comment and the size of every source file |
| `SourceCheck.Rules`, `SignOff.Check` | The header rules and the sign-off check themselves, on sample headers and throw-away commits |
| `Format.Check` | The layout of every C++ file, with clang-format 18 |
| `LinkCheck.Vermilion` | That `vermilion` links no VTE, libsoup, libsecret or expat, and no agent, ctxmon, project or guard code |
| `LinkCheck.Guard`, `Guard.HelpHidesTheHelper` | That `vermilion-guard` needs no GTK, Pango, GtkSourceView or VTE, and that its `--help` names its public options alone |
| `LinkCheck.Rules` | The link check itself, on small libraries built with and without link-time optimisation |
| `LinkCheck.Probe` | That the link check does catch expat, on a small program that reads XML through the project library |
| `InstallCheck.Vermilion` | That an install holds exactly the program, its desktop entry, icons, manual page and AppStream file |
| `DesktopEntry.Valid`, `AppStream.Valid` | The desktop entry and the AppStream file, through their validators |
| `Version.Changelog`, `Changelog.Sections` | That the version agrees with `debian/changelog`, the AppStream file and `CHANGELOG.md` |
| `EarlyOptions.Vermilion`, `EarlyOptions.VermilionIde`, `MakeDefault.Vermilion` | The options each editor answers before the window opens, and the light editor's default-program options |
| `RefusedOptions.VermilionIde` | That the IDE refuses the two default-program options, leaves its home folder untouched, and leaves both out of its `--help` |
| `Icons.Vermilion`, `Icons.VermilionIde` | That each program carries its icon in seven sizes under its own application ID |
| `PpaFiles.Scripts` | That the package's scripts change only their own entry in apt's list of sources |
| `TestResource.RegisteredInOnePlace`, `RunTests.Rules` | That the test programs register their resources once, and the rules of `tools/run_tests.sh` |
| `Workflows.PinnedActions` | That every GitHub action is pinned to a commit |
| `InstallScript.Home`, `PpaUpload.DryRun` | The `.tar.gz` installer in a home folder of its own, and the three source packages |
| `ReleaseVersion.Edit`, `Release.Flow` | The version step of a release, and the whole release script against a throw-away repository with stand-ins for GitHub and Launchpad |

`./tools/run_tests.sh` runs only the test programs that can have changed since they last passed. It judges them by their bytes, the files they read and the system they ran on. `./tools/run_tests.sh --all` runs everything, and a change needs that run before it is submitted. CI and the releases always run every test.

A check whose tool is unavailable (clang-format 18, binutils, `desktop-file-utils`, `appstream`, `dpkg-dev`, debhelper, git, `gresource`) is skipped rather than failed, and a test that needs a display skips itself when there is none.

## CI
GitHub Actions repeats the same build and every test on clean installations of Ubuntu 24.04, 26.04 and 26.10 for each push to `main` and `release/**`, for each pull request into one of those branches and, on a gate branch, for each run started by hand, running the display tests under a virtual X server with a session bus of their own, so that a test that skips for lack of a display fails the run. A second job builds the Debian package on 26.10 and fails on any compiler warning, a third, on pull requests only, checks that every commit carries its author's sign-off, and a fourth builds two fuzz targets with clang 18, for the project files' XML and for an encrypted container's header, and runs each for a minute under AddressSanitizer and UndefinedBehaviorSanitizer, printing any input that breaks one in base64. A gate branch reuses the compiled objects of its previous run, a push that changes only documentation runs nothing, and a pushed `v*` tag drafts a GitHub release with its installation files.

## Installing from the build folder
`cmake --install build --prefix ~/.local` copies the executable, its desktop entry, icons, manual page and AppStream file into your home directory and refreshes that directory's database of file types, so the application menu and a file manager's "Open with" offer Vermilion immediately, provided `~/.local/bin` is on your `PATH`. To uninstall it, run `xargs rm -v < build/install_manifest.txt` and then `update-desktop-database ~/.local/share/applications`.

## Logging
Vermilion logs through GLib under the domain `vermilion`, with every secret masked, and `G_MESSAGES_DEBUG=vermilion` shows its debugging messages, among them three `Start:` lines (the first frame, the first idle moment and the moment the manual is ready, in milliseconds from the launch) and two `Open:` lines for each file a tab opens. Setting `VERMILION_NO_WARMUPS=1` disables the preparatory work done in the background after the start, currently the parsing of the manual, so that a measurement runs without it.

## Other notes
- Spell checking needs Enchant 2, whose package `libenchant-2-dev` the build cannot do without, and its tests check with the US English dictionary of `hunspell-en-us`, as the encrypted projects' tests run the real `cryptsetup` of `cryptsetup-bin`: without either package those tests fail rather than skip.
- The guard of encrypted projects listens for input through X11 and Wayland, so the build needs `libx11-dev`, `libxi-dev`, `libwayland-dev` and `wayland-protocols` 1.40 or later, which Ubuntu 24.04 provides through its updates, and its tests need `libxtst-dev`. The tests that create input run on a private `Xvfb`, from the package `xvfb`, and one runs `sway`; each skips itself when its program is missing.
- The build writes `vermilion-ide.names` beside the IDE, a map of its functions made with binutils, from which the guard names the functions in a crash note, and only for the exact build it belongs to.
- `rsvg-convert`, from the package `librsvg2-bin`, renders the icons from the SVG masters in `res/vedt/`, and CMake stops at configure with the package's name when it is missing.
- `tools/ctxmon_oracle.py` regenerates the expected values of the ctxmon tests from ctxmon's Python original, which only the maintainer holds; the build needs no Python, and the script goes away at gate M6.1.
- `cmake -S . -B fuzz -DVERMILION_FUZZ=ON -DCMAKE_CXX_COMPILER=clang++-18` configures a build folder of its own for the fuzz target, which needs the packages `clang-18` and `libclang-rt-18-dev`, and `cmake --build fuzz --target vermilion_xml_fuzz` builds it; its seeds and dictionary are in `tests/project/fuzz/`, and every input it has found goes into `tests/project/fuzz/found/`, which the ordinary tests replay.
- Git ignores `build/` and `evidence/`, and also `cmake-build-*/` and `.idea/`, the folders an IDE such as CLion leaves behind.
