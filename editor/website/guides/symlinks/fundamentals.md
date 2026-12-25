# Symbolic Links: Fundamentals and Practice

> **Symbolic links guide** · [Overview](index.md) · **Fundamentals** · [History](history.md) · [Security](security.md)

A symbolic link is a file-system object whose content is a path, and this page explains how the kernel resolves such links and how they differ from hard links, junctions, aliases and other pointers. It also covers creating, inspecting, replacing and removing links on Linux, macOS and Windows, how tools and programming languages treat them, and the pitfalls to avoid.

---

## Contents

1. [What a symlink is](#1-what-a-symlink-is)
2. [Names, objects and inodes: the mental model](#2-names-objects-and-inodes-the-mental-model)
3. [Symlinks compared with everything else that "points"](#3-symlinks-compared-with-everything-else-that-points)
4. [How path resolution actually works](#4-how-path-resolution-actually-works)
5. [Anatomy of a symlink on disk](#5-anatomy-of-a-symlink-on-disk)
6. [The `..` problem: logical vs. physical paths](#6-the--problem-logical-vs-physical-paths)
7. [Working with symlinks on Linux and macOS](#7-working-with-symlinks-on-linux-and-macos)
8. [Working with symlinks on Windows](#8-working-with-symlinks-on-windows)
9. [macOS specifics](#9-macos-specifics)
10. [How common tools treat symlinks](#10-how-common-tools-treat-symlinks)
11. [Symlinks from code](#11-symlinks-from-code)
12. [Where symlinks are used in the real world](#12-where-symlinks-are-used-in-the-real-world)
13. [Pitfalls and gotchas](#13-pitfalls-and-gotchas)
14. [Cheat sheet](#14-cheat-sheet)
15. [Glossary](#15-glossary)
16. [References](#16-references)

---

## 1. What a symlink is

A **symbolic link** (also called a **symlink** or **soft link**) is a small file-system object whose entire content is a **path**. When a program opens the symlink, the operating system reads that path and continues resolving it, so the program ends up at whatever the path names, whether a file, a directory, a device or even another symlink.

Three properties follow from "it's just a stored path":

- **It is resolved at access time, not at creation time:** the operating system records not *which* file you meant but only *how to get there*, so if a different object later appears at that path, the link leads to that object.
- **The target doesn't have to exist:** you can create a link to a path that isn't there yet, and a link whose target is deleted becomes **dangling** (or **broken**), remaining in place and failing with "No such file or directory" whenever it is used.
- **It can cross boundaries that other links can't:** because it is a path rather than a reference to a disk object, a symlink can point to another file system, another disk, a network mount or a directory.

```text
$ ls -l
total 4
lrwxrwxrwx 1 me me 10 Dec 19 23:14 rel-link -> target.txt
-rw-r--r-- 1 me me  6 Dec 19 23:14 target.txt
```

The leading `l` and the `->` arrow identify the entry as a link and show what it holds, and its size of **10 bytes** is the length of the string `target.txt`.

---

## 2. Names, objects and inodes: the mental model

To understand symlinks you need to separate **names** from **objects**: on Unix-like file systems, a file's data and metadata (owner, permissions, size, timestamps, where its blocks live) are stored in a structure called an **inode**. A **directory** is a table that maps **names** to inode numbers, so a name is not part of the file but an entry in some directory that refers to it.

```text
 directory /home/me                       inode 4711
 ┌──────────────┬────────┐               ┌────────────────────┐
 │ notes.txt    │  4711  │──────────────▶│ owner, mode, size  │──▶ data blocks
 │ backup.txt   │  4711  │──────────────▶│ link count = 2     │
 │ latest       │  9001  │──┐            └────────────────────┘
 └──────────────┴────────┘  │
                            │             inode 9001 (type: symlink)
                            └────────────▶┌────────────────────┐
                                          │ content: "notes.txt"│
                                          └────────────────────┘
```

- `notes.txt` and `backup.txt` are **hard links**: two names for the *same* inode, neither of which is "the original", and the data is freed only when the link count reaches zero and no process has the file open.
- `latest` is a **symbolic link**, a *different* inode of type "symlink" whose content is the text `notes.txt`, which the kernel interprets as a path whenever someone goes through `latest`.

The table sets out the key differences between the two kinds of link:

| | Hard link | Symbolic link |
|---|---|---|
| Refers to | an inode (the object itself) | a path (a description of where to look) |
| Separate inode? | No | Yes |
| Can point to a directory? | No (forbidden to avoid cycles) | Yes |
| Can cross file systems? | No (inode numbers are per-file-system) | Yes |
| Survives target being renamed? | Yes | No (the path no longer leads there) |
| Survives target being deleted? | Yes (data lives until the last name goes) | No (becomes dangling) |
| Can point to something that doesn't exist? | No | Yes |
| Distinguishable from the "original"? | No, all names are equal | Yes (`lstat` reports type "link") |

---

## 3. Symlinks compared with everything else that "points"

Operating systems have accumulated many pointing mechanisms, and these are often confused with one another:

| Mechanism | Platform | What it stores | Resolved by | Cross-volume | Directories | If target moves |
|---|---|---|---|---|---|---|
| **Symbolic link** | Unix, macOS, Windows (NTFS) | a path | the kernel, transparently | Yes | Yes | Breaks |
| **Hard link** | Unix, macOS, Windows (NTFS) | a reference to the object | the kernel (it *is* the file) | No | No* | Still works (same volume) |
| **Junction** | Windows (NTFS) | an absolute local path | the kernel, transparently | Local volumes only | Only directories | Breaks |
| **Volume mount point** | Windows (NTFS) | a volume GUID | the kernel | n/a | Directory mounts a volume | n/a |
| **Shortcut (`.lnk`)** | Windows | path + metadata + tracking IDs | the Explorer shell only | Yes | Yes | Shell often re-finds it |
| **Alias / bookmark** | macOS | path + file ID + volume info | Finder / Cocoa APIs only | Yes | Yes | Usually still works on the same volume |
| **Firmlink** | macOS (Catalina+) | a fixed system mapping | the kernel | Between system and data volumes | Yes | n/a (system-defined) |
| **Bind mount** | Linux, BSDs | a mount-table entry (not on disk) | the kernel | Yes | Yes | Follows the mounted object |
| **Clone / reflink** | APFS, Btrfs, XFS, ZFS | a copy-on-write *copy* | n/a. It's a real file. | No | No | Independent copy |

\* Linux refuses directory hard links for every user, root included (`link()` fails with `EPERM`); HFS+ on macOS allowed special directory hard links for Time Machine, but APFS does not.

The important practical split is that **symlinks and junctions are transparent to every program**, because the kernel resolves them during path lookup, whereas **shortcuts and aliases are opaque data files** that only the desktop shell understands, so `cat` on a `.lnk` file shows binary gibberish and `cd` into a Finder alias fails.

---

## 4. How path resolution actually works

When a program calls `open("/srv/app/current/config/app.yml")`, the kernel walks the path **one component at a time**:

1. **Pick a starting point:** an absolute path (leading `/`) starts at the process's root directory, and a relative path starts at the current working directory or, for `openat()`-style calls, at a directory file descriptor.
2. **For each component except the last,** look it up in the current directory and act on what it is:
   - If it's a **directory**, step into it, and if it's neither a directory nor a symlink, fail with `ENOTDIR`.
   - If it's a **symlink**, read its content and resolve *that* path, starting from **the directory containing the link** if the target is relative or from `/` if it is absolute, then continue with the remaining components.
3. **For the last component,** whether a symlink is followed **depends on the operation**: `open()` and `stat()` follow it, `lstat()`, `readlink()`, `unlink()` and `rename()` act on the link itself, and `open(..., O_NOFOLLOW)` fails with `ELOOP` rather than follow it.

### A worked example

Suppose a file system holds a relative link, an absolute link and a regular file:

```text
/srv/app/current            -> releases/42          (relative)
/srv/app/releases/42/config -> /etc/myapp           (absolute)
/etc/myapp/app.yml          (a regular file)
```

Resolving `/srv/app/current/config/app.yml` through them takes seven steps, two of which find a symlink:

| Step | Current directory | Component | Found | Action |
|---|---|---|---|---|
| 1 | `/` | `srv` | dir | enter |
| 2 | `/srv` | `app` | dir | enter |
| 3 | `/srv/app` | `current` | **symlink** → `releases/42` | relative, so resolve from `/srv/app` |
| 4 | `/srv/app` | `releases`, `42` | dirs | enter → `/srv/app/releases/42` |
| 5 | `/srv/app/releases/42` | `config` | **symlink** → `/etc/myapp` | absolute, so restart at `/` |
| 6 | `/` | `etc`, `myapp` | dirs | enter → `/etc/myapp` |
| 7 | `/etc/myapp` | `app.yml` | file | final component: open it |

### The rule everyone gets wrong once

> **A relative symlink target is relative to the link's own directory, not to your current directory, and not to where you were when you created it.**

```bash
cd ~
ln -s notes.txt ~/docs/latest     # creates docs/latest -> notes.txt
cat ~/docs/latest                 # looks for ~/docs/notes.txt, NOT ~/notes.txt
```

`ln -s` stores the target string **verbatim**, without checking it, normalizing it or making it relative for you (except GNU `ln -r`, covered below).

### Limits: loops and depth

Because symlinks can form cycles (`a -> b`, `b -> a`) or very long chains, the kernel caps how many it will follow and beyond that fails with **`ELOOP`** ("Too many levels of symbolic links"):

```text
$ ln -s loop2 loop1; ln -s loop1 loop2
$ cat loop1
cat: loop1: Too many levels of symbolic links
```

- **Linux** follows at most **40** symlinks while resolving one pathname; it also had a nesting-depth limit, 5 before Linux 2.6.18 and 8 from then on, until Linux 4.2 made the path walk non-recursive and left only the total limit of 40.
- **POSIX** only guarantees a minimum (`_POSIX_SYMLOOP_MAX` = 8), and `sysconf(_SC_SYMLOOP_MAX)` reports the actual value on systems that define one; on Linux with glibc it returns -1 (no fixed value), even though the kernel stops at 40.
- **Windows** limits a path to **63 reparse points**, fewer when the reparse data is long (31 if each one targets a fully qualified path), and on Windows XP / Server 2003 the limit is 31.
- Separately, if a path *or any intermediate path produced by expansion* exceeds the maximum path length, you get **`ENAMETOOLONG`**.

### Trailing slashes

A trailing `/` forces the final component to be resolved as a directory, so in a lookup **a trailing slash follows a symlink even where it otherwise wouldn't**: `ls -l link` shows the link, while `ls -l link/` lists the target directory's contents. Calls that remove or rename the name itself (`rmdir()`, `unlink()`, `rename()`) instead fail with `ENOTDIR` on `link/`, and both behaviors matter a great deal for `rm` (see [Pitfalls](#13-pitfalls-and-gotchas)).

---

## 5. Anatomy of a symlink on disk

### Content and size

`lstat()` on a symbolic link reports `st_size` equal to the length of the target string, with no trailing NUL:

```text
$ stat -c '%n %F %s' rel-link          # the link itself
rel-link symbolic link 10
$ stat -L -c '%n %F %s' rel-link       # -L follows it
rel-link regular file 6
```

### Fast symlinks

Because most targets are short, file systems store them compactly: on ext2/ext3/ext4, a target **shorter than 60 bytes** is stored directly in the inode, in the space normally used for block pointers, and reading such a **fast symlink** needs no extra disk block. A longer target gets a data block like a tiny file, and other file systems (XFS, Btrfs, APFS, NTFS) have their own inline storage techniques.

### Permissions and ownership

- **Linux ignores a symlink's permission bits:** they always display as `lrwxrwxrwx`, access is determined by the permissions on the *target* and on the directories traversed, and `chmod link` changes the **target**.
- macOS and some BSDs store mode bits on links and offer `lchmod()`, but these bits rarely matter in practice.
- **Ownership does matter:** `chown -h` / `lchown()` change the owner of the link itself, and Linux's `fs.protected_symlinks` hardening (on by default in most distributions) refuses to follow a link in a sticky, world-writable directory such as `/tmp` unless the link belongs to the follower or to the directory's owner, for reasons the [security page](security.md#7-operating-system-defenses) explains.
- Deleting or renaming a symlink is governed by the **directory's** permissions, like any other directory entry.

### Timestamps

A symlink has its own timestamps, which `touch -h`, `lutimes()` and `utimensat(..., AT_SYMLINK_NOFOLLOW)` set, and most tools that preserve times (`cp -a`, `rsync -a`, `tar`) try to preserve link times where the operating system allows.

---

## 6. The `..` problem: logical vs. physical paths

Symbolic links to directories make `..` ambiguous: if `dirlink -> a/b`, then after `cd dirlink`, is `..` the directory containing `dirlink`, or `a`, the real parent of `b`?

The kernel's answer is **physical**, since `..` is always the real parent of the real directory, but most shells (`bash`, `zsh`, `ksh` and POSIX `sh` by default) track a **logical** path string and process `cd ..` by chopping the last component off that string, as this session shows:

```text
$ ln -s a/b dirlink
$ cd dirlink
$ pwd            # logical (shell's view)
/tmp/symtest/dirlink
$ pwd -P         # physical (kernel's view)
/tmp/symtest/a/b
$ cd ..; pwd     # shell processed ".." lexically
/tmp/symtest
$ ls dirlink/..  # but the kernel resolves ".." physically
b
```

- `cd -P` and `pwd -P` use the physical view, `cd -L` and `pwd -L` (the defaults) use the logical one, and `set -P` in bash makes physical the default.
- **Tools that normalize paths as strings** (Python's `os.path.normpath`, Go's `filepath.Clean`, many URL routers) apply logical rules, so `dirlink/../x` "cleans" to `x` although the kernel would open `a/x`. Where the two views disagree, programs can end up reading or writing somewhere unexpected, a classic source of bugs and of security holes; `realpath`, `os.path.realpath`, `filepath.EvalSymlinks` and `fs::canonicalize` give the kernel's answer because they resolve every link.

This ambiguity is the core of the long-running criticism of symlinks, which the [history page](history.md#6-spreading-arguing-and-standardizing-1980s2000s) covers in depth.

---

## 7. Working with symlinks on Linux and macOS

### Creating

```bash
ln -s TARGET LINKNAME          # argument order matches cp SOURCE DEST
ln -s ../shared/config.yml config.yml
ln -s /opt/tool-2.3/bin/tool ~/bin/tool

ln -s TARGET DIRECTORY/        # creates DIRECTORY/<basename of TARGET>

ln -sr shared/config.yml app/config.yml   # GNU only: compute a relative target for you
```

**Mnemonic:** the first argument is what *already exists* (or should) and the second is the *new* name, so anyone who can remember `cp` can remember `ln`.

### Replacing a link safely: `-n` and atomic swaps

Updating a link that points to a **directory** has a notorious trap:

```text
$ mkdir v1 v2
$ ln -s v1 current
$ ln -sf v2 current          # intent: repoint current to v2
$ ls -l current
lrwxrwxrwx 1 me me 2 ... current -> v1        # unchanged!
$ ls -l v1/
total 0
lrwxrwxrwx 1 me me 2 ... v2 -> v2             # oops: a new self-loop inside v1
```

Because `current` resolves to a directory, `ln` treated it as "put the new link *inside* this directory"; the fix is **`-n`** (GNU and BSD/macOS both accept it, and BSD also spells it `-h`), which tells `ln` not to dereference the destination:

```bash
ln -sfn v2 current
```

GNU `ln` (coreutils 8.27 and later) makes this replacement atomic by creating the new link under a temporary name and renaming it over the old one, whereas BSD and macOS `ln -f` unlinks and then creates, so for a moment `current` doesn't exist and a running server can see `ENOENT`. For zero-downtime switches that work everywhere, create the new link under a temporary name yourself and `rename()` it over the old one, since `rename()` replaces the destination entry atomically and doesn't follow a symlink at the destination:

```bash
ln -s releases/43 current.tmp
mv -T current.tmp current          # GNU: -T = treat destination as a plain name

# Portable alternative (macOS, BSD, anywhere with Python):
python3 -c 'import os; os.replace("current.tmp", "current")'
```

This "symlink swap" is how many deployment tools (Capistrano-style `releases/` + `current`) and Kubernetes ConfigMap volumes (a `..data` link swapped to a new timestamped directory) publish new versions atomically.

### Inspecting

```bash
ls -l link                 # shows "link -> target"
ls -lL link                # shows the target's metadata instead
readlink link              # prints the stored target string, verbatim
readlink -f link           # fully resolved absolute path (missing last component is OK)
readlink -e link           # same, but every component must exist
realpath link              # like readlink -f; also realpath -m (nothing needs to exist)
stat link                  # Linux: "File: link -> target", type "symbolic link"
stat -f '%N -> %Y' link    # macOS/BSD syntax
file link                  # "symbolic link to target"
```

On macOS, `readlink -f` and `realpath` exist in recent releases, and on older ones you can install GNU coreutils, which supplies them as `greadlink` and `grealpath`.

### Testing in shell scripts

```bash
[ -L "$p" ]          # true if $p is a symlink (dangling or not); -h is a synonym
[ -e "$p" ]          # true if $p exists AFTER following links. False for dangling links!
[ -L "$p" ] && [ ! -e "$p" ] && echo "dangling"
```

`-e`, `-f` and `-d` all dereference symlinks, so a dangling link fails `-e` even though *something* is there, and a script that does `if [ ! -e x ]; then create x; fi` then fails with "File exists" or writes through the link.

### Finding links

```bash
find . -type l                        # all symlinks
find . -xtype l                       # GNU: dangling symlinks (type after following isn't valid)
find . -type l ! -exec test -e {} \; -print   # portable dangling-link finder
find . -lname '*node_modules*'        # links whose TARGET matches a pattern
find -L . -type f                     # follow links while walking (beware of cycles)
```

`find` has three modes, `-P` (the default: never follow), `-H` (follow only links named on the command line) and `-L` (follow everything), and under `-L` GNU find detects directory cycles and warns about them.

### Removing

```bash
rm link            # removes the link only. The target is untouched.
unlink link        # same, exactly one file
```

**Never put a trailing slash on a directory link you're trying to remove:** as [Pitfalls](#13-pitfalls-and-gotchas) shows, the results range from a harmless error to deleting the target's contents.

### Changing metadata on the link itself

```bash
chown -h user:group link      # change link ownership (without -h, the target changes)
touch -h link                 # set the link's own timestamps
```

---

## 8. Working with symlinks on Windows

Windows has **several** link types, all built on NTFS **reparse points** (a tagged blob attached to a file or directory that tells the I/O system to "reparse" the path), and **`mklink` takes `LINK` first, then `TARGET`**, the reverse of `ln -s`.

| Type | Create with | Targets | Relative? | Network targets? | Privilege needed |
|---|---|---|---|---|---|
| **File symbolic link** | `mklink link target` | files | Yes | Yes (UNC) | `SeCreateSymbolicLinkPrivilege`, *or* Developer Mode |
| **Directory symbolic link** | `mklink /D link target` | directories | Yes | Yes (UNC) | same |
| **Junction** | `mklink /J link target` | directories | **No** (absolute, local) | **No** | none (any user with write access) |
| **Hard link** | `mklink /H link target` | files, same volume | n/a | No | none (`CreateHardLink` opens the target with write-attributes access) |
| **Shortcut** (`.lnk`) | Explorer, or the shell COM API | anything | n/a | Yes | none. But it's not a file-system link. |

### Key differences from Unix symlinks

- **Windows symlinks are typed:** each is created as either a file link or a directory link, the type must match the target, and a file-type link to a directory, or vice versa, behaves badly, whereas Unix links have no type and let the target decide.
- **Creating them is privileged by default:** since Vista, creation has required `SeCreateSymbolicLinkPrivilege`, which only administrators hold by default, but starting with **Windows 10 version 1703 (Creators Update)**, enabling **Developer Mode** lets any user create symlinks without elevation, provided the program passes the `SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE` flag to `CreateSymbolicLinkW`, as `mklink` does. Junctions have never needed special privilege, which is why many tools silently fall back to them for directories.
- **Remote evaluation is policy-controlled:** `fsutil behavior set SymlinkEvaluation` determines whether the system follows local→local, local→remote, remote→local and remote→remote links, and by default remote→local and remote→remote are disabled to limit attacks via network shares.
- **Junctions are absolute,** so a junction that points to `C:\data` breaks if the drive letter changes or the folder is copied to another machine.

### Commands

```bat
:: cmd.exe (comments go on their own lines; cmd has no trailing comments)

:: file symlink
mklink notes.txt C:\Users\me\Documents\notes.txt
:: directory symlink
mklink /D current D:\releases\43
:: junction
mklink /J legacy C:\new\location
:: list reparse points (links and junctions)
dir /AL
:: dump the reparse data
fsutil reparsepoint query current
:: show the remote-link policy
fsutil behavior query SymlinkEvaluation
```

```powershell
# PowerShell
New-Item -ItemType SymbolicLink -Path current -Target D:\releases\43
New-Item -ItemType Junction     -Path legacy  -Target C:\new\location
Get-Item current | Select-Object Name, LinkType, Target
Get-ChildItem -Attributes ReparsePoint            # find links
```

### Deleting safely on Windows

- Remove a **directory symlink or junction** with `rmdir link` in cmd or by deleting it in Explorer; either way, only the link is removed.
- **Do not use `del link` on a directory link:** `del` treats a directory argument as "delete the files *inside*" and will happily delete the files in the target.
- Windows PowerShell 5.1's `Remove-Item` mishandles directory links, failing with an error or asking about child items, whereas PowerShell 6.0 and later remove only the link; if in doubt, `cmd /c rmdir link` is the safe option.

### Interop notes

- **Git for Windows** checks symlinks out as plain text files containing the target path unless `core.symlinks=true` *and* the user can create symlinks (admin or Developer Mode).
- **WSL** creates Linux-style symlinks on its own file systems and can create NTFS symlinks on `/mnt/c` under the right conditions, while Cygwin and MSYS2 historically emulated symlinks with special files when native ones weren't available, with results that depend on configuration.
- **Archives**: ZIP and tar files containing symlinks extract inconsistently on Windows, where some tools create copies, some create links and some fail.

---

## 9. macOS specifics

- **Aliases versus symlinks:** Finder's *Make Alias* creates an **alias**, not a symlink, and an alias stores a path *plus* the file's unique ID and volume information, so it usually survives the target being moved on the same volume. Only Apple's frameworks understand aliases, so in Terminal they are opaque files and `cd` into one fails; symlinks are made with `ln -s`, and Finder shows both with the same arrow badge, which confuses people.
- **Bookmarks** (`NSURL` bookmark data) are the modern API-level successor to aliases, and sandboxed apps use security-scoped bookmarks to remember file access.
- **Firmlinks:** since macOS Catalina, the read-only system volume and the writable data volume have been stitched together with **firmlinks**, system-defined bidirectional links that you can't create yourself (`/Users`, for example, actually lives on `/System/Volumes/Data`).
- **Root-level links:** because `/` is read-only on modern macOS, you can't `ln -s` at the top level; instead, you list entries in `/etc/synthetic.conf` and the system creates them at boot.
- **APFS** supports symlinks and file hard links, but **not directory hard links** (HFS+ allowed them for Time Machine).
- **Case-insensitivity:** the default APFS volume is case-insensitive, so `Link` and `link` collide, which matters for repositories that contain both and has been at the root of real Git vulnerabilities.
- macOS's BSD userland differs from GNU in flags (no `ln -r`, `stat -f` instead of `stat -c`, and BSD semantics for `cp`, `find` and `tar`), and the table in the next section notes the main differences.

---

## 10. How common tools treat symlinks

A tool that encounters a symlink can **follow** it (dereference it, acting on the target) or **preserve** it (act on the link itself), and both the defaults and the flags that switch between the two vary from tool to tool:

| Tool | Default behavior | Follow | Preserve / don't follow |
|---|---|---|---|
| `ls` | shows the link with `-l`, `-d` or `-F`; plain `ls dirlink` lists the target directory | `-L`, `-H` | `-d` |
| `stat` | describes the link | `-L` | (default) |
| `cat`, editors, most programs | follow | | |
| `cp` (GNU) | follows for single files; **preserves** links found while recursing (`-R` implies `-P`) | `-L`; `-H` (command-line args only) | `-P`, `-d`; `-a` preserves |
| `cp` (macOS/BSD) | `-R` copies links as links | `-L`, `-H` | `-P` (default with `-R`) |
| `mv` | moves the link itself (a rename) | | |
| `rm` | removes the link | | |
| `chmod` (GNU) | changes the **target** of a link named on the command line; ignores links met during `-R` | `-L` with `-R` (coreutils 9.5+) | `-h`, `-P` (coreutils 9.5+); links have no meaningful mode on Linux |
| `chown` | changes the **target** | (default) | `-h`; with `-R`, `-P` is the default |
| `du` | doesn't follow | `-L` | (default) |
| `find` | doesn't follow (`-P`) | `-L`, `-H` | (default) |
| `tar` (GNU and bsdtar) | **stores links as links** | `-h` / `--dereference` (bsdtar: `-L`, `-h`) | (default) |
| `zip` (Info-ZIP) | **follows** (stores the file's contents) | (default) | `-y` / `--symlinks` |
| `rsync` | without `-l`, **skips** symlinks; `-a` implies `-l` | `-L` (copy referent), `--copy-unsafe-links` | `-l`; `--safe-links` drops links pointing outside the tree |
| `git` | stores the link (mode `120000`, blob = target string) | | `core.symlinks=false` checks out plain text files |
| `scp` (recursive) | follows links | | (use `rsync` or `tar` to preserve) |

Two lessons follow from the table: **"backup" tools that follow links can duplicate data or loop forever**, while tools that preserve links can produce a backup whose links dangle once it is restored elsewhere, and moving data between tools (`zip` → `unzip` on another OS, `scp -r`) is where links silently turn into copies.

---

## 11. Symlinks from code

### The universal operations

| Operation | POSIX C | Python | Go | Rust | Node.js | Java |
|---|---|---|---|---|---|---|
| Create | `symlink(target, link)` | `os.symlink(target, link)` | `os.Symlink(target, link)` | `std::os::unix::fs::symlink(target, link)` | `fs.symlink(target, link)` | `Files.createSymbolicLink(link, target)` ⚠️ |
| Read target | `readlink()` | `os.readlink()` / `Path.readlink()` | `os.Readlink()` | `fs::read_link()` | `fs.readlink()` | `Files.readSymbolicLink()` |
| Is it a link? | `lstat()` + `S_ISLNK` | `os.path.islink()` / `Path.is_symlink()` | `os.Lstat()` + `ModeSymlink` | `Path::is_symlink()` | `fs.lstat().isSymbolicLink()` | `Files.isSymbolicLink()` |
| Metadata without following | `lstat()`, `fstatat(..., AT_SYMLINK_NOFOLLOW)` | `os.lstat()`, `os.stat(p, follow_symlinks=False)` | `os.Lstat()` | `fs::symlink_metadata()` | `fs.lstat()` | `Files.readAttributes(p, ..., NOFOLLOW_LINKS)` |
| Fully resolve | `realpath()` | `os.path.realpath()` / `Path.resolve()` | `filepath.EvalSymlinks()` | `fs::canonicalize()` | `fs.realpath()` | `Path.toRealPath()` |

⚠️ **Argument order is not consistent:** most APIs follow `ln -s` (target first), but **Java's `createSymbolicLink` and Windows' `mklink` and `CreateSymbolicLinkW` take the link first**, and PowerShell uses named parameters (`-Path` = link, `-Target` = target). Rust on Windows has `std::os::windows::fs::symlink_file` and `symlink_dir` because Windows links are typed, and Node's `fs.symlink` takes an optional `type` (`'file'`, `'dir'`, `'junction'`) that matters only on Windows.

### C details worth knowing

```c
char buf[PATH_MAX];
ssize_t n = readlink(path, buf, sizeof buf - 1);
if (n == -1) { /* error */ }
buf[n] = '\0';                 /* readlink does NOT NUL-terminate */
/* If n == sizeof buf - 1 the target may have been truncated: retry with a bigger buffer. */
```

- `readlink()` returns the number of bytes, **does not add a terminating NUL** and truncates silently; `lstat().st_size + 1` is a good buffer-size hint, but some pseudo-file systems (like Linux's `/proc`) report a size of 0 for their links, so loop until the result fits.
- `open(path, O_NOFOLLOW)` fails with `ELOOP` if the **final component** is a symlink but does *not* protect intermediate components.
- `open(path, O_CREAT | O_EXCL)` **never follows a symlink at the final component**, so if a dangling link is there it fails with `EEXIST` instead of creating the target. Plain `O_CREAT` without `O_EXCL` *will* follow a dangling link and create the file it points to, and the [security page](security.md#3-anatomy-of-a-toctou-race) explains why that matters.
- On Linux, `open(path, O_PATH | O_NOFOLLOW)` gives you a file descriptor for the **link itself**, usable with `fstatat(fd, "", ..., AT_EMPTY_PATH)` and similar calls.
- The `*at()` family (`openat`, `fstatat`, `readlinkat`, `symlinkat`, `unlinkat`, `renameat`) resolves relative to a directory file descriptor, which is essential for writing code that isn't confused by links changing underneath it.
- Linux's `openat2()` (5.6+) adds `RESOLVE_NO_SYMLINKS`, `RESOLVE_BENEATH`, `RESOLVE_IN_ROOT` and more to control resolution of *every* component, and newer macOS releases provide `O_NOFOLLOW_ANY`.

### Python gotchas

```python
import os, shutil
from pathlib import Path

os.path.exists("dangling")      # False! (follows the link)
os.path.lexists("dangling")     # True  (checks the name itself)
Path("dangling").is_symlink()   # True

os.walk(top)                    # followlinks=False by default
shutil.copytree(src, dst)       # symlinks=False by default: COPIES THE CONTENTS links point to
shutil.copytree(src, dst, symlinks=True)   # preserve links as links
shutil.copy("link", "out")      # follows (follow_symlinks=True by default)
shutil.rmtree(path)             # removes links, doesn't follow them; uses a
                                # race-resistant fd-based walk where supported
os.path.realpath(p)             # resolves links (kernel's view)
os.path.normpath(p)             # purely lexical: "a/link/../b" -> "a/b", which may be WRONG
```

### Node.js gotchas

- `fs.existsSync()` returns `false` for a dangling link, so use `fs.lstatSync()` inside `try` instead.
- Node's module resolver uses **real paths** by default, so a package symlinked into `node_modules` (`npm link`, pnpm) resolves its own dependencies relative to its real location unless Node runs with `--preserve-symlinks`.

### Go gotchas

- `filepath.Walk` and `filepath.WalkDir` do **not** follow symlinks to directories, and `filepath.Clean` is lexical, never consulting the file system, whereas `filepath.EvalSymlinks` is the resolving version.
- Go 1.24 added **`os.Root`**, a directory handle whose methods refuse to let paths or symlinks escape it, which makes it the easiest safe way to open untrusted relative paths.

---

## 12. Where symlinks are used in the real world

| Use | How symlinks help |
|---|---|
| **Atomic deployments** | `current -> releases/2026-12-19-1` is swapped with `rename()`, so every lookup of `current` finds either the old release or the new one, never a missing link. Rollback means swapping back. |
| **Shared libraries** | `libfoo.so -> libfoo.so.1 -> libfoo.so.1.2.3`. The linker uses the unversioned name at build time. Programs record the **soname** (`libfoo.so.1`), and `ldconfig` maintains the soname link (`libfoo.so.1 -> libfoo.so.1.2.3`) so minor upgrades don't require relinking. The unversioned `libfoo.so` link comes from the development package. |
| **Choosing between alternatives** | Debian-family systems: `/usr/bin/editor -> /etc/alternatives/editor -> /usr/bin/vim.basic`. |
| **Service enablement** | `systemctl enable` creates links in `*.wants/` directories. Older SysV init used `/etc/rc?.d/S20foo -> ../init.d/foo`. |
| **Merged `/usr`** | On most modern Linux distributions, `/bin -> usr/bin`, `/lib -> usr/lib` and so on. |
| **Stable device names** | udev creates `/dev/disk/by-uuid/…`, `/dev/disk/by-label/…` and `/dev/serial/by-id/…` links to whatever kernel name the device got this boot. |
| **Package managers** | Homebrew links from `/opt/homebrew/bin` into versioned "Cellar" directories. Nix and Guix build user environments as trees of links into an immutable store. pnpm hard-links package files from a content-addressed store into `node_modules/.pnpm` and builds the dependency tree from symlinks to those folders. |
| **Virtual environments** | Python's `venv` links `bin/python` to the base interpreter (on POSIX). |
| **Dotfiles** | Keep configs in a Git repository and link them into `$HOME`, by hand or with GNU Stow. |
| **Moving data transparently** | Move a huge directory to another disk and leave a link behind so paths don't change. |
| **Compatibility paths** | Keep an old path working after reorganizing (`/usr/tmp -> ../var/tmp`, Windows' `Documents and Settings` junction). |
| **Multi-call binaries** | BusyBox and similar tools install one binary with dozens of links (`ls`, `cp`, `sh` → `busybox`). The program checks `argv[0]` to decide what to be. |
| **Kernel introspection** | Linux's `/proc/self/exe`, `/proc/<pid>/cwd` and `/proc/<pid>/fd/*` look like links but are **"magic links"**: they resolve to the actual object even if it was deleted or isn't reachable by any path. |

---

## 13. Pitfalls and gotchas

1. **Relative targets are relative to the link's directory,** so create links from the directory they'll live in or use `ln -sr` (GNU), and verify them with `readlink -f`.

2. **Relative versus absolute is a trade-off,** because each kind survives a different kind of move:
   - *Relative* links survive moving or copying the whole tree (good for repositories, archives, containers), but break if you move the link alone.
   - *Absolute* links survive moving the link alone, but break if the tree is mounted elsewhere, for example inside a container or a chroot, where `/` means something different.

3. **`ln -sf` into a directory link creates a link inside the target directory;** use `ln -sfn`, which GNU `ln` carries out atomically, or the portable temp-name-plus-`rename` pattern.

4. **Trailing slashes on directory links are dangerous with `rm`,** since only the slash-less `rm link` removes just the link:
   - `rm -r link/` asks to remove *the directory the link resolves to*: on GNU/Linux (tested with coreutils 9.4) it **deletes everything inside the target** and then reports `cannot remove 'link/': Not a directory`, or, with `-f` as in the common `rm -rf link/`, deletes the contents **silently**, with no message at all and exit status 0. Other `rm` implementations behave differently, which is a reason in itself never to do this.
   - `rm -rf link/*` deletes the target's contents (all but dot-files, which `*` doesn't match) on every system, because the shell expands the glob through the link.
   - In bash, a second Tab on a directory link adds that trailing slash, so it is easily done by accident.

5. **`-e`/`exists` checks report dangling links as missing,** so check `-L` / `lexists` / `lstat` when the real question is whether anything is at that name.

6. **Recursive tools may follow links into locations you didn't intend**, giving backups that balloon, `chown -R` that changes system files, `find -L` that loops and indexers that cross onto network mounts, so know your tool's default (see [Section 10](#10-how-common-tools-treat-symlinks)).

7. **String-based path normalization lies in the presence of links,** because `a/link/../b` is not necessarily `a/b`, so resolve with the kernel (`realpath`) when correctness matters.

8. **Symlinks in shared or attacker-writable locations are a security matter:** `/tmp`, upload directories, extracted archives, shared volumes and anything else another user can write to are where an attacker's swap can separate a check on a path from a later use of that path. The [security page](security.md#3-anatomy-of-a-toctou-race) covers these races; in short, open with no-follow flags, work from file descriptors, and confine resolution with `openat2`/`os.Root`-style APIs (see its [section 8](security.md#8-writing-link-safe-code)).

9. **Windows link types and privileges:** the file or directory type must match the target, creation may fail for non-admins without Developer Mode, junctions are absolute and local-only, and a directory link must never be removed with `del`.

10. **Archives and cross-platform transfers:** depending on tool and OS, links may be stored as links, stored as copies or dropped, and extracting someone else's archive that contains links can write outside the extraction directory if the extractor isn't careful.

11. **Case-insensitive file systems:** on default macOS and Windows volumes `Foo` and `foo` are the same name, so a repository containing a directory `Foo/` and a link `foo` can make Git write files in unexpected locations, and several Git vulnerabilities came from exactly this.

12. **Web servers and file sharing:** Apache's `FollowSymLinks` and `SymLinksIfOwnerMatch`, nginx's `disable_symlinks` and Samba's `wide links` / `follow symlinks` all decide whether users can publish arbitrary files through links, and Apache's own documentation warns that the owner-match check is subject to races and isn't a security boundary.

13. **Stale caches:** some programs resolve a link once at startup, or a language runtime caches real paths, so swapping the link doesn't take effect until a restart, which is why deployment tools often reload services after the swap.

---

## 14. Cheat sheet

```bash
# create
ln -s TARGET LINK                     # TARGET first, like cp
ln -sr path/to/target path/to/link    # GNU: relative target computed for you
ln -sfn NEWTARGET LINK                # replace a link even if it points to a directory

# atomic replace
ln -s NEWTARGET LINK.tmp && mv -T LINK.tmp LINK                       # GNU
ln -s NEWTARGET LINK.tmp && python3 -c 'import os; os.replace("LINK.tmp","LINK")'

# inspect
ls -l LINK; readlink LINK; readlink -f LINK; realpath LINK; stat LINK

# test
[ -L p ]                 # is a link
[ -L p ] && [ ! -e p ]   # is a dangling link

# find
find . -type l           # all links
find . -xtype l          # dangling (GNU)
find . -lname 'PATTERN'  # by target text

# remove
rm LINK                  # NEVER: rm -r LINK/   or   rm -rf LINK/*

# metadata on the link itself
chown -h u:g LINK; touch -h LINK

# shell navigation
cd -P DIR; pwd -P        # physical (kernel) view
```

```bat
:: Windows cmd.exe. Note: LINK comes first, TARGET second.

:: file link
mklink LINK TARGET
:: directory link
mklink /D LINK TARGET
:: junction (absolute, local, no special privilege needed)
mklink /J LINK TARGET
:: remove a directory link or junction safely (never del)
rmdir LINK
:: list links
dir /AL
```

---

## 15. Glossary

- **Symlink / symbolic link / soft link:** a file-system object containing a path that the operating system follows during path resolution.
- **Target:** the path stored in a symlink, or the object it currently resolves to.
- **Hard link:** an additional directory entry (name) for the same inode; all of an inode's hard links are equal.
- **Inode:** the on-disk structure holding a file's metadata and data locations; directory entries map names to inodes.
- **Dangling / broken link:** a symlink whose target doesn't currently exist.
- **Dereference / follow:** act on the object the link resolves to rather than on the link.
- **`lstat` versus `stat`:** `lstat` describes the link itself, `stat` describes what it resolves to.
- **Fast symlink:** a symlink whose target is stored inside the inode (ext2/3/4: under 60 bytes).
- **`ELOOP`:** the error returned for too many links during resolution (a loop or an overly long chain), and for `O_NOFOLLOW` hitting a link.
- **Logical versus physical path:** the shell's string-based view of where you are versus the kernel's actual directory.
- **Reparse point:** the NTFS mechanism underlying Windows symlinks, junctions and mount points.
- **Junction:** a Windows directory link that's absolute and local-only, and doesn't need special privilege to create.
- **Magic link:** a Linux `/proc` entry that looks like a symlink but resolves directly to a kernel object.
- **Alias / bookmark:** macOS application-level references that store a file ID as well as a path.
- **TOCTOU:** time-of-check-to-time-of-use, a race in which the object a name refers to changes between checking it and using it; symlinks are the classic tool for exploiting such races.

---

## 16. References

- Linux `path_resolution(7)`, `symlink(7)`, `symlink(2)`, `readlink(2)`, `open(2)` and `openat2(2)` manual pages: <https://man7.org/linux/man-pages/>
- GNU Coreutils manual, *ln invocation* and *cp invocation*: <https://www.gnu.org/software/coreutils/manual/>
- ext4 documentation, *The Contents of inode.i_block*: <https://docs.kernel.org/filesystems/ext4/ifork.html>
- Microsoft, *mklink*: <https://learn.microsoft.com/windows-server/administration/windows-commands/mklink>
- Microsoft, *Reparse Points*: <https://learn.microsoft.com/windows/win32/fileio/reparse-points>
- Windows Developer Blog, *Symlinks in Windows 10!* (Dec 2016): <https://blogs.windows.com/windowsdeveloper/2016/12/02/symlinks-windows-10/>
- Git for Windows, *Symbolic Links*: <https://gitforwindows.org/symbolic-links>
- Apple, *Aliases and Symbolic Links* (archived *File System Overview*, 2011): <https://developer.apple.com/library/archive/documentation/MacOSX/Conceptual/BPFileSystem/Articles/Aliases.html>
- Howard Oakley, *Explainer: Links, Aliases and Bookmarks*: <https://eclecticlight.co/2022/01/01/explainer-links-aliases-and-bookmarks/>
- Go Blog, *Traversal-resistant file APIs* (Go 1.24, `os.Root`): <https://go.dev/blog/osroot>
- Python documentation, `os`, `shutil` and `pathlib`: <https://docs.python.org/3/library/>
