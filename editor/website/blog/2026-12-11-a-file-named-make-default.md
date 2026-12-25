# The file that changed your default programs

Until version 0.1.2, typing `vermilion *` in a folder could change your default programs instead of opening the files, provided that the folder held a file named `--make-default`.

## How a file name became an option

The shell, not the program, expands `*`: Vermilion receives the folder's file names as its arguments, and an argument that happens to be the name of a file looks exactly like an option typed by hand. Vermilion answered its five early options, `--help`, `-h`, `--version`, `--make-default` and `--revert-default`, wherever they appeared, and `--` did not end the options. In a folder holding `a.txt` and an empty file named `--make-default`, `vermilion *` therefore made Vermilion the default program for all 33 file types it handles and rewrote `~/.config/mimeapps.list`. A file named `--revert-default` restored the earlier choices just as quietly.

## An old trap

It is the trap behind `rm *` in a folder that holds a file named `-rf`, and the usual defences are the same: `--`, after which every argument is a file name, and `./*`, which gives each name a path that cannot start with a dash. A security review of the code by Claude Opus found the bug on 7 December and rated it low, and we reproduced it before planning the fix.

## The fix

Version 0.1.2 makes the two options that change something outside the editor count only as the sole argument, and lets `--` end the options for every argument after it, `--diff` included. One case remains, a folder whose only file is named `--make-default`, because there `vermilion *` is exactly that option alone and no program can tell the two apart. The manual's topic on [command-line options](../../docs/manual/command-line-options.md) therefore recommends `vermilion -- *` or `vermilion ./*` for it.

## What we took from it

An option that changes something outside the editor, here the desktop's choice of programs, should be hard to trigger by accident, and the same thinking shaped the next fix: in 0.1.3 those two options stopped asking GLib to rewrite `mimeapps.list` and began editing the file themselves, leaving its other lines, its comments and its permissions as they were, which is a story for another post.
