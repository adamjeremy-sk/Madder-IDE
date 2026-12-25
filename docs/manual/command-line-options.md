# Command-line options

## Opening files from a terminal
`vermilion file1 file2 ...` starts the editor and opens every file in a separate tab, in the order given. A relative
name is resolved from the directory in which the command was typed, and a file that is already open merely becomes the
active tab. Without a name, `vermilion` starts as On start in Settings specifies, with a blank page or with the tabs
of the previous quit (see [The window and tabs](window-and-tabs.md)), and files named on the command line open instead
of those tabs. Every file that opens moves to the top of File → Open Recent (see [Opening and saving
files](open-and-save.md)).

If the editor is already running, the files open as new tabs in its window, which comes forward; an untouched blank
document is replaced by the first file that opens, whereas text that you have typed is never replaced.

## Files that do not exist
For every name that does not exist, the terminal asks `'name' does not exist. Create it? (Y/n)`: Y, yes or simply
Enter creates an empty file and opens it, n or no skips the name, and any other answer repeats the question. The
editor remains usable while a question waits in the terminal, and Ctrl+C in that terminal ends only that command, not
the running editor.

When there is no terminal to ask (the command was started from a launcher, or its input is redirected), nothing is
created, and the status bar reports "name does not exist".

A name whose directory does not exist cannot be created: the terminal and the status bar report "Could not create
name" and give the reason. A name on a network share that does not answer within half a second is not asked about
either: the other files open, and that one follows when the share answers, or is reported as missing then.

## What is refused
A folder ("name is a directory, not a file"), a device or any other entry that is not a regular file, and a location
that is not on this computer, are not opened; the reason appears in the terminal and, once every other file is
finished, in the status bar.
In the terminal, a control character within a name appears as a backslash code, such as `\u001b` for Escape, so that
a file name cannot send commands to the terminal.

## Comparing two files
`vermilion --diff FILE1 FILE2` displays FILE1 beside FILE2 in the Compare window (see [Comparing
texts](comparing-with-disk.md)) instead of opening them in tabs, with FILE1 on the left and FILE2 on the right.
`--diff` may appear before, between or after the two names, and relative names are resolved from the directory in
which the command was typed.

- When Vermilion is not running, exclusively the Compare window opens, in the colours, font and tab width of your
  settings, and the command ends when you close the window and every editor window opened meanwhile.
- When Vermilion is already running, its Compare window displays the two files, whether the one already open or a new
  one over the editor, and the command ends as soon as both files have been read.
- Refresh (F5) reads both files again, and a file that has disappeared by then produces "Cannot compare: 'name' is
  missing."
- Nothing opens, nothing is asked or created, and the command ends with exit status 1 when the files cannot be
  compared: not exactly two names ("--diff needs exactly two files: vermilion --diff FILE1 FILE2"), a nonexistent name
  ("name does not exist"), a folder, another entry that is not a regular file, or a location that is not on this
  computer. The reason appears in the terminal.
- When one of the names lies on a network share that does not answer, the command waits for it, and after 5 seconds
  says so in the terminal.
- A file that is too large, resembles a binary file or contains an excessively long line still opens the window, which
  explains why it cannot compare.
- It is not a replacement for `git difftool`: when Vermilion is already running, the command does not wait until you
  have examined the files, and every comparison appears in the same window.

## Your default program for text files
`vermilion --make-default` records the programs that you previously chose for 33 types of text and source files and
then makes Vermilion your default program for all of them: plain text, empty files, C, C++, Python, shell scripts,
Markdown, JSON, YAML, TOML, CMake, makefiles, logs, patches, Java, C#, Go, Rust, JavaScript, CSS, Perl, Ruby, Lua, PHP,
SQL, XML, Meson, systemd units, README and ChangeLog files. It reports the number of types for which Vermilion has
become the default, which is lower when a desktop-specific setting keeps a type with another program.

`vermilion --revert-default` restores the recorded programs for the types that still open in Vermilion, wherever those
programs are still installed, gives the remaining such types back to the system's default and empties the record, so
that a later `--make-default` records your choices again. Both options change only your own choices, in
`~/.config/mimeapps.list`, and whenever they change something they end with "A file manager that is already open may
need a restart to see the change.", because a file manager reads the default programs only once, when it starts.
Everything else in that file stays as it was: its permissions, its comments, the settings of other programs and, when
the file is a link to a copy kept elsewhere, the link. When the file cannot be read as a list of default programs,
`--make-default` reports an error and changes nothing.

## Options
- `--help` or `-h` prints a brief usage summary and exits without opening a window.
- `--version` prints the program's name and version on a single line, identical to the version in Help → About, and
  exits without opening a window.
- `--make-default` and `--revert-default` change your default programs, as described above, but only as the sole
  argument: among other arguments either one is a file name, so `vermilion *` opens a file named `--make-default`.
- `--diff` compares two files, as described above.
- `--` ends the options: every argument after it is a file name, so `vermilion -- --help` opens a file named `--help`,
  and `vermilion --diff -- --make-default a.txt` compares those two files.

Every option except `--diff` works without a graphical display, for example over SSH, and never reaches an editor that
is already running. To open a file whose name resembles an option, write `--` before it or the name with a directory,
for example `./--help`. In a folder whose only file is named `--make-default`, `vermilion *` would change your default
programs, which `vermilion -- *` or `vermilion ./*` avoids. A file named `--help` or `--version` among the names a
wildcard gives prints the usage or the version instead, and one named `--gapplication-service` stops the editor with
"GApplication service mode takes no arguments."; `vermilion -- *` and `vermilion ./*` avoid these too. Every option
added in future versions is likewise described on this page.
