# Symbolic Links: Security and Symlink Races

> **Symbolic links guide** · [Overview](index.md) · [Fundamentals](fundamentals.md) · [History](history.md) · **Security**

This page explains how symbolic links become attack tools: how time-of-check-to-time-of-use (TOCTOU) races work and are won, which real-world vulnerabilities they have caused, and which operating-system defenses and coding practices actually hold. It is written for developers, reviewers and administrators who need to find and fix these bugs, and its code samples set vulnerable patterns beside safe replacements.

---

## Contents

1. [Symlinks in 60 seconds](#1-symlinks-in-60-seconds)
2. [Why symlinks are a security problem](#2-why-symlinks-are-a-security-problem)
3. [Anatomy of a TOCTOU race](#3-anatomy-of-a-toctou-race)
4. [How races are won in practice](#4-how-races-are-won-in-practice)
5. [A catalog of attack patterns](#5-a-catalog-of-attack-patterns)
6. [Case studies](#6-case-studies)
7. [Operating-system defenses](#7-operating-system-defenses)
8. [Writing link-safe code](#8-writing-link-safe-code)
9. [Reviewing and testing for link bugs](#9-reviewing-and-testing-for-link-bugs)
10. [Quick reference: unsafe → safe](#10-quick-reference-unsafe--safe)
11. [Glossary](#11-glossary)
12. [References](#12-references)

---

## 1. Symlinks in 60 seconds

A **symbolic link** is a file-system entry that contains a **path**: when a program opens it, the kernel substitutes that path and continues the lookup, a process the [Fundamentals](fundamentals.md#4-how-path-resolution-actually-works) page explains in detail. Three facts about symlinks drive every problem on this page:

1. **A symlink is resolved every time it's used**, by whoever uses it, with that process's privileges.
2. **Anyone who can write to a directory can create a symlink in it** pointing *anywhere*, including files they can't read or write themselves.
3. **A name is not an object:** the file a path refers to can change between one system call and the next if someone renames, deletes or replaces any component along the way.

Together these facts define the core risk: **a privileged program that handles paths in a directory an attacker can write to can be manipulated into operating on files of the attacker's choosing.**

---

## 2. Why symlinks are a security problem

### The confused deputy

Most symlink vulnerabilities are **confused-deputy** problems: the attacker can't touch `/etc/shadow`, but a root-owned service, a setuid program, a backup job, a container runtime or a CI agent can. If that deputy can be tricked into reading, writing, deleting, `chmod`-ing or `chown`-ing a path the attacker controls, a symlink converts "a path I control" into "a file I want".

### Two families

| Family | What happens | Needs precise timing? | Example |
|---|---|---|---|
| **Link following** (static) | The program simply follows a link that's already in place, into somewhere it shouldn't go | No | A web server serves `~user/public_html/x -> /etc/passwd`; an archive extractor writes through a link it created a moment earlier |
| **Link races** (TOCTOU) | The program checks a path, then uses it. The attacker swaps in a link in between | Yes, but the timing is easier to achieve than it looks | A root cron job checks that `/tmp/report` isn't a link, then opens it; the attacker replaces it in between |

### The precondition to look for

> Nearly every real vulnerability has this shape: **a process with more privilege than the attacker resolves a path that contains at least one component in a directory the attacker can write to.**

"Writable by the attacker" includes more than `/tmp`: users' home directories (when root operates on them), upload and cache directories, shared volumes between containers, build directories, extracted archives, cloned repositories, `C:\ProgramData` subfolders with loose permissions, and per-user temporary directories that a privileged service operates on.

---

## 3. Anatomy of a TOCTOU race

**TOCTOU** (time-of-check-to-time-of-use, also written TOCTTOU) means the program makes a decision based on the state of a name, then acts on the name, assuming the state hasn't changed, an assumption that is false on a multi-user file system because path resolution is repeated at every system call.

### 3.1 The classic: `access()` then `open()`

`access()` checks permissions against the *real* user ID so that setuid programs can ask whether the invoking user could open a file, which makes an `access()` check followed by `open()` the textbook race:

```c
/* VULNERABLE: setuid-root helper that writes a file for the invoking user */
if (access(path, W_OK) == 0) {          /* CHECK: as the real user */
    int fd = open(path, O_WRONLY);       /* USE:   as root           */
    write(fd, buf, len);
}
```

| Time | Victim (setuid root) | Attacker (unprivileged) |
|---|---|---|
| t0 | | creates `path` as a normal file they own |
| t1 | `access(path, W_OK)` → OK | |
| t2 | | `rm path; ln -s /etc/passwd path` |
| t3 | `open(path, O_WRONLY)` → **opens `/etc/passwd` as root** | |
| t4 | writes attacker-influenced data into `/etc/passwd` | |

The check and the use each resolved the name independently, the kind of defect that Matt Bishop and Michael Dilger formalized in 1996 as a **TOCTTOU binding flaw**, in which a name's binding to an object changes between two references to it. Their paper, *Checking for Race Conditions in File Accesses*, illustrated it with a `/tmp` → `/etc/passwd` example of this `access()`/`open()` race that used a hard link rather than a symlink as the alias. In 2004, Dean and Hu noted that before stack-smashing exploits became fashionable, races like this were a standard step in privilege escalation on Unix systems.

### 3.2 The `/tmp` attack: predictable names in shared directories

Because `/tmp` is world-writable, anyone can create names in it, and a privileged program that uses a **predictable** name there is exposed even without an explicit check:

```bash
# Victim: a root cron job
echo "$REPORT" > /tmp/nightly-report.txt     # opens with O_CREAT|O_TRUNC, following links

# Attacker, any time before the job runs:
ln -s /etc/shadow /tmp/nightly-report.txt
```

`O_CREAT` without `O_EXCL` follows a symlink at the final component, so root truncates and overwrites `/etc/shadow`, though only where `fs.protected_symlinks` is off: on most current distributions that setting stops root from following an attacker-owned link in sticky `/tmp` (Section 7.2). Variants use a *dangling* link to make root **create** a file somewhere new (`/etc/cron.d/x`, `/root/.ssh/authorized_keys`), or pre-create a regular file so root **appends to** or **reads from** attacker-controlled data.

### 3.3 Why "check harder" can't fix it

Every variant of "first verify, then act" on a **name** has the same flaw, no matter how thorough the verification:

```python
# VULNERABLE, all of them:
if not os.path.islink(p): open(p, "w")                    # lstat, then open
if os.path.realpath(p).startswith(SAFE_DIR): open(p)      # resolve, then open
if os.stat(p).st_uid == user_uid: os.chown(p, ...)        # stat, then chown
if not os.path.exists(p): open(p, "w")                    # exists, then create
```

The check and the use are separate system calls that each resolve the path independently, and Rust's security advisory for CVE-2022-21658 (Section 6) makes the same point: adding your own checks before calling the function doesn't help, because the checks are just as racy.

**The fix is never a better check; it is to stop resolving the name twice**, either by making the single operation itself refuse links (`O_NOFOLLOW`, `O_EXCL`, `RESOLVE_*`) or by resolving once into a **file descriptor or handle** and performing all further checks and actions through that handle (Section 8).

---

## 4. How races are won in practice

A common objection is that "the window is only microseconds", but history says otherwise:

- **Repetition:** cron jobs, services, package managers and CI agents run the same code repeatedly, so an attacker can try thousands of times.
- **Multiple cores:** on modern multicore machines the attacker's swapping loop runs in parallel with the victim.
- **Notifications:** Linux's inotify (and similar APIs elsewhere) notifies the attacker exactly when the victim touches a file, so the swap can be synchronized with the check.
- **Atomic swaps:** Linux's `renameat2(..., RENAME_EXCHANGE)` atomically exchanges two names, so a loop that exchanges "a real directory" and "a symlink to `/`" means the path is always one or the other, never missing; the published reproducers for the Docker `docker cp` bug in Section 6 used this technique.
- **Slowing the victim down:** in 2005, Borisov, Johnson, Sastry and Wagner showed that **filesystem mazes** (extremely deep directory trees and long chains of links that fall out of the kernel's caches) make the victim's path lookup slow enough that the attacker wins essentially every race. Their paper defeated a proposed defense that relied on the attacker having to win many consecutive races.
- **Pausing the victim (Windows):** **opportunistic locks** let a process be notified, with the victim's operation held, at the instant a particular file is opened, which researchers such as James Forshaw of Google Project Zero used to turn races into deterministic exploits; the public *symboliclink-testing-tools* demonstrate the techniques.

**Assume any race that exists can be won.**

---

## 5. A catalog of attack patterns

### 5.1 Predictable temporary files

*Pattern:* a privileged program creates or opens a fixed or guessable name in a shared directory.
*Impact:* overwrite, create or read arbitrary files.
*Fix:* `mkstemp`/`mkdtemp`/`tmpfile`/`O_TMPFILE`, language temp-file APIs, private temporary directories, `O_CREAT|O_EXCL|O_NOFOLLOW`.

### 5.2 Validate-then-use path containment

*Pattern:* "make sure the requested path is inside `/srv/data`", implemented by resolving (`realpath`) or inspecting the path and then opening it later; another common form joins a trusted root with an untrusted relative path and checks for `..`, forgetting that a symlink *inside* the root can point outside.
*Impact:* reading or writing outside the intended tree, the root cause of many container-runtime and file-server vulnerabilities.
*Fix:* resolution confined by the kernel (`openat2` with `RESOLVE_BENEATH`/`RESOLVE_IN_ROOT`), or libraries built on it (Go `os.Root`, libpathrs), or a component-by-component walk with `O_NOFOLLOW`.

### 5.3 Recursive operations

*Pattern:* recursive delete, `chown`, `chmod`, copy or scan, run by a privileged process over a tree that an attacker can modify. The tool checks whether an entry is a directory rather than a link and then descends into it by name, while the attacker swaps the directory for a symlink in between.
*Impact:* deleting, re-owning or re-permissioning arbitrary trees.
*Fix:* fd-based traversal (`openat(..., O_DIRECTORY|O_NOFOLLOW)` for each child, then `unlinkat`/`fchownat`/`fchmod` relative to that descriptor), or dropping privileges to the tree owner first.

### 5.4 Archive extraction and repository checkout

*Pattern:* an archive (tar, zip, a package, a container image layer) or a Git repository contains a symlink entry such as `x -> /etc` and a subsequent file entry `x/cron.d/evil`, so a naive extractor creates the link and then writes the file *through* it. Variants abuse absolute paths, `..` in link targets, hard links, or case-insensitive file systems where `X` and `x` collide.
*Impact:* arbitrary file write, often leading to code execution (cron files, shell profiles, Git hooks).
*Fix:* extract into an empty directory using confined opens; refuse absolute and escaping link targets; never write through a link the archive created; on Python use `tarfile` extraction filters (`filter="data"`) on a patched version.

### 5.5 Serving user-controlled trees

*Pattern:* web servers, FTP/SFTP servers, Samba shares, backup restores and "download my files" features serve a directory users can write to, where a user plants `link -> /etc/passwd` or `link -> /home/otheruser`.
*Impact:* information disclosure across users, and sometimes unauthorized writes.
*Fix:* disable link following wherever users control content: Apache's own documentation warns that `SymLinksIfOwnerMatch` can be raced and shouldn't be treated as a security restriction, nginx's `disable_symlinks on` opens each path component with `openat(O_NOFOLLOW)` to avoid races, and Samba's `wide links` should stay off.

### 5.6 Privileged writes into user-owned locations

*Pattern:* a root daemon writes logs, caches, crash dumps, sockets or PID files into a directory a user owns, or `chown`s files there "to fix permissions".
*Impact:* the user redirects the name to a system file, as in the classic case of `chown -R user ~user` run as root.
*Fix:* do the work as the user (drop privileges or impersonate), use `O_NOFOLLOW` and `fchown` on a descriptor you opened yourself, or keep root-written files in root-owned directories.

### 5.7 Magic links

*Pattern:* Linux `/proc/<pid>/exe`, `/proc/<pid>/fd/*` and `/proc/<pid>/root` resolve directly to kernel objects, bypassing ordinary path resolution.
*Impact:* in **CVE-2019-5736**, a malicious container could overwrite the host's `runc` binary through `/proc/self/exe`.
*Fix:* `RESOLVE_NO_MAGICLINKS`, careful handling of `/proc` inside containers, and runtimes that re-exec from a sealed copy of themselves.

### 5.8 Windows file-system redirection

*Pattern:* a privileged Windows service operates on a path under a user-writable directory (a temporary or log folder, a `ProgramData` subfolder). The user replaces a folder with a **junction** (no privilege required), optionally combined with **Object Manager symbolic links** to retarget a single file name, and uses **oplocks** to win the timing.
*Impact:* arbitrary file delete, overwrite or create as SYSTEM, which usually leads to code execution (for example, by planting a DLL).
*Fix:* impersonate the client before file operations; lock down ACLs on folders privileged code uses; open with `FILE_FLAG_OPEN_REPARSE_POINT` and inspect attributes; verify the final path with `GetFinalPathNameByHandleW` on the *handle*; enable **RedirectionGuard** for the process.

### 5.9 Hard links, the cousin

Hard links aren't symlinks, but they cause the same confused-deputy problems: a user hard-links a root-owned file into a directory where a privileged program will `chmod` or `chown` it. Linux's `fs.protected_hardlinks` (on by default on most distributions) and Windows' 2019 requirement of write-attributes access to a hard link's target address this.

---

## 6. Case studies

### Python `shutil.rmtree` (reported 2008, fixed 2012)

In December 2008, a bug report showed that if root ran `shutil.rmtree('/tmp/attack')`, a user could pause it (in the demonstration, by suspending the process with Ctrl-Z) and swap `/tmp/attack` for a symlink to a sensitive directory, which `rmtree` would then delete. The fix landed in **Python 3.3** (2012): on platforms with the necessary descriptor-relative functions (opening, listing and unlinking relative to a directory descriptor), `rmtree` walks the tree **by file descriptor**, and programs can check `shutil.rmtree.avoids_symlink_attacks` to see whether the safe version is in use.

### Rust `std::fs::remove_dir_all`: CVE-2022-21658 (January 2022)

Rust's `remove_dir_all` was documented not to follow symlinks, and it tried to honor that by **checking** whether each entry was a link before recursing. According to the Rust Security Response WG's advisory, that check-then-delete created a TOCTOU window: an attacker could replace a directory with a symlink after the check, tricking a privileged program into deleting files the attacker couldn't otherwise delete. The fix (Rust 1.58.1) made the operating system enforce no-follow through descriptor-relative calls instead of having the library check first, and the advisory also warned that adding checks before calling the function wouldn't help.

### Docker `docker cp`: CVE-2018-15664 (disclosed May 2019)

Aleksa Sarai showed that the Docker daemon's archive code behind `docker cp` resolved a path inside the container and *then* operated on it, while the container could still change its own file system. A process in the container that ran `RENAME_EXCHANGE` in a loop, swapping a symlink to `/` with an empty directory, could make the daemon resolve the path on the **host** as root, giving read-write access to the host file system. The NVD entry attributes the bug to the daemon not doing archive operations on a frozen file system or from inside a chroot, and a similar flaw in Podman was assigned CVE-2019-10152.

### runc mount races: CVE-2021-30465 (May 2021)

runc releases up to 1.0.0-rc94 could be tricked by a container configuration with crafted volumes: an attacker swapped a mount's **target** with a symlink during setup, so runc bind-mounted host directories into the container, allowing an escape. It is the familiar pattern of validating a path and then using it by name, and this family of vulnerabilities motivated work on **libpathrs** and the kernel's `openat2()`.

### runc again: CVE-2025-31133 and CVE-2025-52565 (November 2025)

Disclosed alongside a third bug (CVE-2025-52881, which can redirect runc's writes to procfs and bypass LSM labels), these let an attacker who controls container mount configuration break out of the container:

- **CVE-2025-31133:** runc "masks" sensitive paths by bind-mounting the container's `/dev/null` over them, so if the attacker replaces `/dev/null` with a symlink to a procfs file, runc bind-mounts that target read-write instead.
- **CVE-2025-52565:** the same technique applied to the `/dev/console` bind-mount from `/dev/pts/$n`, where replacing `/dev/pts/$n` with a symlink lets the target be mounted over `/dev/console`.

The CNCF's write-up notes they could be triggered with custom mount configurations, including those in Dockerfiles (`RUN --mount=…`); the lesson is that container runtimes resolve paths inside file systems the attacker controls, and every path operation has to be done by descriptor with confined resolution.

### Git: CVE-2024-32002 (May 2024)

On file systems that are **case-insensitive and support symlinks** (the defaults on Windows and macOS), a crafted repository with submodules could make Git write files into the `.git/` directory instead of the submodule's working tree. That allowed a hook to run **during a recursive `git clone`**, before the user could inspect anything; GitHub rated the bug critical, and the fixed releases were 2.45.1, 2.44.1, 2.43.4, 2.42.2, 2.41.1, 2.40.2 and 2.39.4. Repository contents are untrusted input, and links combined with case folding make name comparisons unreliable.

### Python `tarfile` extraction filters: CVE-2025-4517 and others (June 2025)

Python added **extraction filters** to `tarfile` (PEP 706; `filter="data"` refuses absolute paths, escaping links and other dangerous members), and Python 3.14 makes `"data"` the default, but in June 2025 the Python Security Response Team disclosed several bypasses, together with fixes for the related CVE-2024-12718 and CVE-2025-4435:

- **CVE-2025-4517** (critical): arbitrary writes outside the extraction directory with `filter="data"`, via a path-length overflow in the `realpath`-based check.
- **CVE-2025-4138**: creating arbitrary symlinks outside the extraction directory.
- **CVE-2025-4330**: causing the filter to be ignored, so that symlink targets can point outside the destination directory.

Containment checks built by resolving paths as strings are fragile, so upgrade, and treat archives as hostile.

### Windows: services, junctions and RedirectionGuard (2019–2025)

Microsoft's June 2025 post introducing **RedirectionGuard** describes the textbook case: a privileged service cleans up its temporary folder, an unprivileged user replaces that folder with a junction to `C:\Windows\System32`, and the cleanup deletes system files. After requiring write-attributes access for hard-link targets (2019) and previewing a "redirection trust" mitigation (BlueHat IL 2020), Microsoft shipped RedirectionGuard in Windows 11 as an opt-in process mitigation: junctions created by non-administrators aren't followed by processes that enable it.

### Summary

| Year | Target | Pattern | Root cause |
|---|---|---|---|
| 1996 | Unix setuid programs | `/tmp` binding races | check/use on names (Bishop & Dilger) |
| 2008–12 | Python `shutil.rmtree` | recursive delete race | check-then-descend by name |
| 2019 | Docker `docker cp` | symlink exchange during copy | resolve-then-use on a live container file system |
| 2019 | runc | magic link `/proc/self/exe` | writable host binary via magic link |
| 2021 | runc | mount-target swap | validate-then-mount by name |
| 2022 | Rust `remove_dir_all` | recursive delete race | library check instead of OS-enforced no-follow |
| 2024 | Git | submodule + link + case folding | name comparison on case-insensitive FS |
| 2025 | Python `tarfile` | extraction filter bypass | string/realpath containment checks |
| 2025 | runc | `/dev/null` and `/dev/console` swaps | symlinks followed in an attacker-writable container file system; mount source not verified |
| 2025 | Windows services | junction redirection | privileged ops in user-writable folders |

---

## 7. Operating-system defenses

These defenses reduce exposure system-wide; none replaces correct code, but they make many old bugs unexploitable.

### 7.1 The sticky bit

On a directory with the sticky bit (`/tmp` is `drwxrwxrwt`), only an entry's owner, the directory's owner or root can **delete or rename** it. That stops users from deleting each other's files, but it **doesn't** stop an attacker from creating a name *first*, which is exactly what `/tmp` attacks do.

### 7.2 Linux link and creation restrictions

| sysctl | Since | When set to 1 |
|---|---|---|
| `fs.protected_symlinks` | 3.6 (2012) | A symlink in a **sticky, world-writable** directory is followed only if the follower owns the link, or the directory's owner owns the link. |
| `fs.protected_hardlinks` | 3.6 (2012) | Users can create a hard link only to files they own or can read and write. |
| `fs.protected_regular` | 4.19 (2018) | In sticky world-writable directories, `O_CREAT` opens of an **existing** regular file owned by someone else (and not by the directory owner) fail. `2` extends this to group-writable sticky directories. |
| `fs.protected_fifos` | 4.19 (2018) | Same, for FIFOs. |

```bash
sysctl fs.protected_symlinks fs.protected_hardlinks fs.protected_regular fs.protected_fifos
```

Most distributions enable the first two by default, and systemd enables the 4.19 pair by default. **Know the limits:** apart from `protected_hardlinks`, these only apply to *sticky, world-writable* directories (with value 2, also group-writable sticky ones); a directory writable by one service account, a shared container volume, an upload directory or a user's home directory gets **no** protection from them.

### 7.3 Private temporary directories

- **Linux and macOS:** systemd's `PrivateTmp=yes` gives a service its own `/tmp` and `/var/tmp`, **pam_namespace** can give each user a polyinstantiated `/tmp`, and macOS gives each user a private `$TMPDIR` under `/var/folders/...`.
- **Windows:** `%TEMP%` is per-user, and as part of its redirection-attack work, Microsoft also added `GetTempPath2`, which gives SYSTEM processes a locked-down `C:\Windows\SystemTemp` instead of the world-writable `C:\Windows\Temp`.

### 7.4 Kernel APIs for confined resolution

Linux 5.6 added `openat2()`, whose `resolve` flags restrict path resolution:

| Flag | Effect |
|---|---|
| `RESOLVE_NO_SYMLINKS` | fail (`ELOOP`) if *any* component is a symlink |
| `RESOLVE_NO_MAGICLINKS` | refuse `/proc`-style magic links |
| `RESOLVE_BENEATH` | fail (`EXDEV`) if resolution would leave the starting directory via `..`, an absolute path or a symlink |
| `RESOLVE_IN_ROOT` | treat the starting directory as `/` for this call (absolute links and `..` are clamped inside, like a per-call `chroot`) |
| `RESOLVE_NO_XDEV` | refuse to cross mount points |
| `RESOLVE_CACHED` (5.12+) | succeed only from the cache, for fast paths in `io_uring` and similar |

With `RESOLVE_BENEATH` or `RESOLVE_IN_ROOT`, the kernel returns `EAGAIN` if a concurrent rename means it can't guarantee that `..` didn't escape, and callers should retry; versions of glibc before 2.43 (January 2026) have no `openat2()` wrapper, so programs built against them must use `syscall(SYS_openat2, ...)`.

**Elsewhere:** FreeBSD offers `O_RESOLVE_BENEATH` (added in 2020 to mirror Linux's `RESOLVE_BENEATH`) and Capsicum capability mode, and macOS offers `O_NOFOLLOW_ANY` (no symlinks anywhere in the path) on newer releases, while every POSIX system has `O_NOFOLLOW` (final component only) and the `*at()` family.

### 7.5 Windows

- **RedirectionGuard** (Windows 11): an opt-in process mitigation (`PROCESS_MITIGATION_REDIRECTION_TRUST_POLICY`, with audit and enforce modes) that blocks following junctions created by non-administrators.
- **Hard-link creation** requires write-attributes access to the target (since 2019).
- **`SymlinkEvaluation` policy** (`fsutil behavior`) controls following links across local and remote boundaries; keep remote→local and remote→remote disabled unless you need them.
- **Symlink creation privilege:** granting it broadly, or enabling Developer Mode on servers, enlarges the attack surface, but junctions don't need any privilege, so treat any user-writable directory as redirectable either way.

### 7.6 Mandatory access control

SELinux and AppArmor policies limit what a confused deputy can reach even when a link redirects it, so treat mandatory access control (MAC) as defense in depth, not a fix. For example, the runc advisories noted that the default AppArmor profiles of Docker and Podman block most of the writes CVE-2025-31133 needs, though not for every masked path, and not when combined with the LSM-bypass bug.

---

## 8. Writing link-safe code

### Principles

1. **Never check a name and then use the name:** resolve it once into a file descriptor or handle, then check and act **through the handle** (`fstat`, `fchmod`, `fchown`, `read`, `write`).
2. **Make the kernel refuse, instead of checking yourself,** with `O_NOFOLLOW`, `O_CREAT|O_EXCL`, `RESOLVE_*` or `FILE_FLAG_OPEN_REPARSE_POINT`.
3. **Work relative to directory descriptors:** once you hold a descriptor for a directory, renames *above* it can't redirect operations made relative to it (`openat`, `fstatat`, `unlinkat`, `renameat`, `mkdirat`).
4. **Confine resolution to a root** when handling untrusted relative paths (`openat2` with `RESOLVE_BENEATH`/`RESOLVE_IN_ROOT`, Go `os.Root`, libpathrs, Rust `cap-std`, or a manual no-follow walk).
5. **Act with the requester's privileges:** drop privileges (`seteuid`, `setfsuid`, a helper process running as the user) or impersonate the client (Windows) before operating on their files, so the kernel's own permission checks protect you.
6. **Create files safely:** unique names, exclusive creation, restrictive modes (`mkstemp`, `mkdtemp`, `O_TMPFILE`, language temp-file APIs).
7. **Do recursive work by descriptor**, or use library functions that do (Python's `rmtree`, fixed Rust `remove_dir_all`, GNU coreutils' openat-based traversal).
8. **Publish atomically** with `rename()` over the destination, never delete-then-create.
9. **Treat archives, repositories, images, uploads and shared volumes as hostile input.**
10. **Know what `O_NOFOLLOW` doesn't do:** it only protects the *last* component, so `/tmp/attacker-dir/file` opened with `O_NOFOLLOW` still follows a symlinked `attacker-dir`.

### 8.1 Creating temporary files (C)

```c
#define _GNU_SOURCE                       /* needed for O_TMPFILE */
/* VULNERABLE: predictable name, follows links, races with other users */
FILE *f = fopen("/tmp/myapp.tmp", "w");

/* SAFE: unique name, created with O_CREAT|O_EXCL, mode 0600 */
char tmpl[] = "/tmp/myapp-XXXXXX";
int fd = mkstemp(tmpl);
if (fd == -1) { perror("mkstemp"); exit(1); }
/* ... use fd; unlink(tmpl) when done ... */

/* SAFE (Linux): an unnamed file that never appears in the directory */
int fd2 = open("/tmp", O_TMPFILE | O_RDWR | O_CLOEXEC, 0600);
```

If you must create a specific name, use `open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600)`: `O_EXCL` never follows a symlink at the final component, so a planted link or dangling link causes `EEXIST` rather than a write elsewhere.

### 8.2 Opening an existing file without being redirected at the last step (C)

```c
#define _GNU_SOURCE
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

/* Open an existing regular file, refusing a symlink at the last component
   and confirming that what we opened is the object lstat() described. */
int open_checked(const char *path) {
    struct stat before, after;
    if (lstat(path, &before) == -1 || !S_ISREG(before.st_mode)) return -1;
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd == -1) return -1;
    if (fstat(fd, &after) == -1 ||
        before.st_dev != after.st_dev || before.st_ino != after.st_ino) {
        close(fd);              /* the name was swapped between lstat and open */
        return -1;
    }
    return fd;                  /* from here on, use only fd */
}
```

The `lstat` here isn't a security check: the `O_NOFOLLOW` open is what refuses links, and the `fstat` comparison detects a swap of one regular file for another, while intermediate directories still need the protection shown in the next example.

### 8.3 Confining a path to a directory (C, Linux 5.6+)

```c
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <linux/openat2.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Open relpath inside root_fd. The kernel refuses "..", absolute paths and
   symlinks that would take resolution outside root_fd (EXDEV). */
int open_beneath(int root_fd, const char *relpath, int flags, mode_t mode) {
    struct open_how how = {
        .flags   = (unsigned long long)(flags | O_CLOEXEC),
        .mode    = (flags & O_CREAT) ? mode : 0,
        .resolve = RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS,
    };
    int fd;
    do {
        fd = (int)syscall(SYS_openat2, root_fd, relpath, &how, sizeof how);
    } while (fd == -1 && errno == EAGAIN);   /* retry after a concurrent rename */
    return fd;
}
```

Use `RESOLVE_IN_ROOT` instead when links inside the tree should work as if the tree were `/`, which is what you want for a container root file system, or `RESOLVE_NO_SYMLINKS` to forbid links entirely.

### 8.4 Doing the work as the user (C, setuid programs)

```c
/* Replace access()+open() with an open performed under the real user's identity,
   so the kernel checks permission and opens in one atomic step. */
int open_as_real_user(const char *path, int flags) {
    uid_t saved = geteuid();
    if (seteuid(getuid()) == -1) return -1;
    int fd = open(path, flags | O_NOFOLLOW | O_CLOEXEC);
    int err = errno;
    if (seteuid(saved) == -1) abort();      /* never continue with unknown identity */
    errno = err;
    return fd;
}
```

Because `seteuid` changes credentials for the whole process, multithreaded programs should prefer a small helper process that permanently drops to the user, or Linux's per-thread `setfsuid` used carefully.

### 8.5 Python: no-follow walk inside a root

The Python standard library has no `openat2` wrapper, but its `dir_fd` support makes a strict walk straightforward; this version refuses **any** symlink:

```python
import os

def open_beneath(root_fd: int, relpath: str, flags: int = os.O_RDONLY, mode: int = 0o600) -> int:
    """Open relpath inside the directory root_fd without following any symlink.

    Walks one component at a time with O_NOFOLLOW, so a symlink anywhere in
    the path makes the open fail (ELOOP or ENOTDIR) instead of escaping.
    """
    parts = [p for p in relpath.split("/") if p not in ("", ".")]
    if not parts or any(p == ".." for p in parts):
        raise ValueError("refusing empty path or '..' component")
    dir_fd = os.dup(root_fd)
    try:
        for part in parts[:-1]:
            next_fd = os.open(part, os.O_RDONLY | os.O_DIRECTORY | os.O_NOFOLLOW, dir_fd=dir_fd)
            os.close(dir_fd)
            dir_fd = next_fd
        return os.open(parts[-1], flags | os.O_NOFOLLOW, mode, dir_fd=dir_fd)
    finally:
        os.close(dir_fd)

root = os.open("/srv/uploads", os.O_RDONLY | os.O_DIRECTORY)
fd = open_beneath(root, "user42/avatar.png")           # OK
# open_beneath(root, "user42/evil")   -> OSError ELOOP if evil is a symlink
# open_beneath(root, "escape/secret") -> OSError ENOTDIR if escape is a symlink
```

Other Python essentials, covering temporary files, archives, recursive deletion and atomic publishing:

```python
import tempfile, tarfile, shutil

with tempfile.NamedTemporaryFile(dir=private_dir, delete=True) as f: ...  # unique + O_EXCL
d = tempfile.mkdtemp()                                                    # mode 0700

with tarfile.open(archive) as tar:
    tar.extractall(dest, filter="data")   # refuse links/paths escaping dest (3.12+ and backports;
                                          # default in 3.14). Keep Python patched: see CVE-2025-4517.

assert shutil.rmtree.avoids_symlink_attacks   # True on platforms with fd-based support
os.replace("current.tmp", "current")          # atomic publish
```

### 8.6 Go: `os.Root`

```go
root, err := os.OpenRoot("/srv/uploads")   // Go 1.24+
if err != nil { return err }
defer root.Close()

f, err := root.Open(userSuppliedName)      // fails for "../x", absolute paths,
if err != nil { return err }               // and links that point outside the root
defer f.Close()
```

`os.Root` allows `..` and links that stay inside the root and rejects anything that escapes ("path escapes from parent"), but, as its documentation notes, it doesn't stop traversal of mount points inside the root, such as Linux bind mounts. Before 1.24, `github.com/google/safeopen` filled this gap, as does the fd-based `OpenInRoot` in `github.com/cyphar/filepath-securejoin` (v0.3.0+, Linux only; its older string-based `SecureJoin` is racy).

### 8.7 Rust

- Make sure you're on a Rust release with the CVE-2022-21658 fix (1.58.1 or later) if you use `remove_dir_all` on attacker-writable trees.
- For confined access, the Bytecode Alliance's **`cap-std`** crate provides capability-style `Dir` handles whose operations can't escape the directory.
- `std::fs::symlink_metadata` corresponds to `lstat`, and `OpenOptionsExt::custom_flags(libc::O_NOFOLLOW)` adds no-follow on Unix.

### 8.8 Windows (Win32)

- **Impersonate** the calling client (`RpcImpersonateClient`, `ImpersonateNamedPipeClient`, …) before operating on paths it supplied or controls, so access checks use the client's token.
- Open with `FILE_FLAG_OPEN_REPARSE_POINT` to get the link itself, check `FILE_ATTRIBUTE_REPARSE_POINT`, and refuse or handle as appropriate.
- After opening, call `GetFinalPathNameByHandleW` **on the handle** to see where you actually are, then operate only through that handle.
- Keep privileged working directories under locked-down ACLs, avoid operating as SYSTEM inside folders that standard users can write to, and opt the process into **RedirectionGuard** where supported.

### 8.9 Archive extractors (any language)

1. Extract into a **new, empty** directory you created.
2. Reject entries with absolute paths, `..` components, or (on Windows) drive letters and device names.
3. Reject or neutralize **symlink and hard-link entries** whose targets are absolute or would resolve outside the destination; the simplest policy is to drop links entirely unless you need them.
4. Never write a file entry *through* a link created by an earlier entry: open every path with confined resolution (`RESOLVE_BENEATH`, a no-follow walk, or an equivalent).
5. Don't apply ownership or setuid bits from the archive unless you fully trust it.
6. Watch for case-insensitive and Unicode-normalizing file systems, where different names can collide.

---

## 9. Reviewing and testing for link bugs

### Code-review questions

- Does this code run with more privilege than someone who can write to any directory along the paths it touches?
- Is there a **check** on a path (`access`, `stat`, `lstat`, `exists`, `islink`, `realpath`, `resolve`, `startswith`) followed by a **use** of the same path?
- Are temporary files created with fixed or guessable names, and is `O_EXCL` (or an API that implies it) used?
- Does a recursive operation (`rm -r`, `chown -R`, `chmod -R`, copy, scan) run as root over user-writable trees?
- Are untrusted relative paths joined to a root and opened by name, rather than through `openat2`/`os.Root`/a no-follow walk?
- Does an extractor or checkout process create links and subsequently write through them?
- On Windows, does a SYSTEM service operate on files under `ProgramData`, user profiles or temporary folders without impersonation?

### Search patterns that find bugs

```bash
grep -rnE '\baccess\s*\(' --include='*.c'                       # access() in privileged code
grep -rnE '"/tmp/[A-Za-z0-9_.-]+"'                              # hard-coded temp names
grep -rnE 'os\.path\.(exists|islink|isfile)\(' --include='*.py' # check-then-use candidates
grep -rnE 'realpath|EvalSymlinks|canonicalize|\.resolve\(\)'    # resolve-then-use candidates
grep -rnE 'extractall\(' --include='*.py'                       # is filter= set?
```

Not every hit is a bug, but each marks a place to ask "what if the path changes right after this line?" The second pattern matches only names directly under `/tmp`; adding `/` to its character class (`'"/tmp/[A-Za-z0-9_./-]+"'`) also catches nested names such as `"/tmp/dir/file"`.

### Observing behavior

- `strace -f -e trace=%file your-program` (Linux) or `dtruss`/`fs_usage` (macOS) or Process Monitor (Windows) shows every path a program resolves; look for the same path resolved twice, and for opens without `O_NOFOLLOW`/`O_EXCL` in shared directories.
- Check `sysctl fs.protected_*` on test and production systems so you know which protections you're relying on.

### Testing your own code against races

The standard technique for testing your own software is to run the operation under test in a loop while a second process repeatedly swaps the path between a benign object and a symlink (on Linux, `renameat2(..., RENAME_EXCHANGE)` makes the swap atomic). If the operation **ever** touches the symlink's target, it's vulnerable, and such tests belong in a disposable VM or container, run against targets you own.

---

## 10. Quick reference: unsafe → safe

| Unsafe | Safe replacement |
|---|---|
| `access(p, W_OK)` then `open(p)` in setuid code | drop to the real user's identity, then `open(p, flags \| O_NOFOLLOW)` |
| `fopen("/tmp/app.tmp", "w")` | `mkstemp`, `O_TMPFILE`, `tempfile`, `os.CreateTemp` |
| `open(p, O_CREAT\|O_TRUNC)` in a shared dir | `open(p, O_CREAT\|O_EXCL\|O_NOFOLLOW, 0600)` |
| `if not islink(p): open(p)` | `open(p, O_NOFOLLOW)` and handle `ELOOP` |
| `if realpath(p).startswith(root): open(p)` | `openat2(rootfd, rel, RESOLVE_BENEATH)`, `os.Root`, no-follow walk |
| `stat(p)` then `chmod(p)`/`chown(p)` | `fd = open(p, O_NOFOLLOW)`, then `fstat(fd)`, `fchmod(fd)`, `fchown(fd)` |
| recursive delete by path as root | fd-based traversal (`openat`/`unlinkat`), patched library functions, or drop privileges |
| `rm link && ln -s new link` to publish | `ln -s new link.tmp && rename(link.tmp, link)` |
| `tar.extractall(dest)` on untrusted input | `tar.extractall(dest, filter="data")` on a patched Python; confined extraction elsewhere |
| Apache `SymLinksIfOwnerMatch` as a security boundary | no link following in user-controlled trees; nginx `disable_symlinks on`; kernel-level enforcement |
| SYSTEM service writing in user-writable folders | impersonate the client, lock ACLs, `GetFinalPathNameByHandleW`, RedirectionGuard |

---

## 11. Glossary

- **TOCTOU / TOCTTOU:** time-of-check-to-time-of-use, a race where state verified at one moment changes before it's relied on.
- **Confused deputy:** a privileged program tricked into misusing its authority on behalf of a less-privileged party.
- **Symlink-exchange attack:** repeatedly swapping a path between a benign object and a symlink to catch a victim mid-operation.
- **Filesystem maze:** deep directory and link structures used to slow path resolution and widen race windows.
- **Magic link:** a Linux `/proc` entry that resolves directly to a kernel object rather than through a path.
- **Junction:** a Windows directory link that any user can create in a folder they control.
- **Oplock:** a Windows opportunistic lock, abused to pause a victim at a chosen file operation.
- **Sticky directory:** a directory where only an entry's owner, the directory owner or root may delete or rename entries.
- **Confined resolution:** path lookup that the kernel or library guarantees won't leave a given directory (`RESOLVE_BENEATH`, `RESOLVE_IN_ROOT`, `os.Root`).

---

## 12. References

- M. Bishop and M. Dilger, *Checking for Race Conditions in File Accesses*, Computing Systems 9(2), 1996: <https://www.usenix.org/legacy/publications/compsystems/1996/spr_bishop.pdf>
- D. Dean and A. J. Hu, *Fixing Races for Fun and Profit: How to Use access(2)*, USENIX Security 2004: <https://www.usenix.org/legacy/events/sec04/tech/full_papers/dean/dean_html/accessopen.html>
- N. Borisov, R. Johnson, N. Sastry, D. Wagner, *Fixing Races for Fun and Profit: How to Abuse atime*, USENIX Security 2005: <https://www.usenix.org/conference/14th-usenix-security-symposium/fixing-races-fun-and-profit-how-abuse-atime>
- D. Tsafrir et al., *Portably Solving File TOCTTOU Races with Hardness Amplification*, FAST 2008: <https://www.usenix.org/legacy/event/fast08/tech/full_papers/tsafrir/tsafrir_html/index.html>
- Linux `openat2(2)` manual page (see also `open(2)` and `path_resolution(7)`; its note that glibc has no wrapper predates glibc 2.43): <https://man7.org/linux/man-pages/man2/openat2.2.html>
- glibc NEWS (2.43 adds `openat2`): <https://raw.githubusercontent.com/bminor/glibc/master/NEWS>
- Linux kernel documentation, `/proc/sys/fs/` (`protected_symlinks`, `protected_hardlinks`, `protected_regular`, `protected_fifos`): <https://docs.kernel.org/admin-guide/sysctl/fs.html>
- K. Cook, *fs: symlink restrictions on sticky directories* (LWN copy of the November 2011 RFC, where the sysctl was called `protected_sticky_symlinks`; merged in Linux 3.6 as `protected_symlinks`): <https://lwn.net/Articles/468215/>
- Python issue 4489, *shutil.rmtree is vulnerable to a symlink attack*: <https://bugs.python.org/issue4489>
- Rust Security Response WG, *Security advisory for the standard library (CVE-2022-21658)*: <https://blog.rust-lang.org/2022/01/20/cve-2022-21658/>
- A. Sarai, *CVE-2018-15664: docker (all versions) is vulnerable to a symlink-race attack*, oss-security, May 2019: <https://www.openwall.com/lists/oss-security/2019/05/28/1>
- NVD, CVE-2018-15664: <https://nvd.nist.gov/vuln/detail/CVE-2018-15664>
- A. Sarai, *CVE-2021-30465: runc <1.0.0-rc95 vulnerable to symlink-exchange attack*, oss-security, May 2021: <https://www.openwall.com/lists/oss-security/2021/05/19/2>
- A. Sarai, *runc container breakouts via procfs writes: CVE-2025-31133, CVE-2025-52565, and CVE-2025-52881*, oss-security, Nov 2025: <https://www.openwall.com/lists/oss-security/2025/11/05/3>
- runc security advisory GHSA-9493-h29p-rfm2 (CVE-2025-31133; AppArmor coverage): <https://github.com/opencontainers/runc/security/advisories/GHSA-9493-h29p-rfm2>
- CNCF, *runc container breakout vulnerabilities: a technical overview* (Nov 2025): <https://www.cncf.io/blog/2025/11/28/runc-container-breakout-vulnerabilities-a-technical-overview/>
- GitHub Blog, *Securing Git: Addressing 5 new vulnerabilities* (CVE-2024-32002): <https://github.blog/open-source/git/securing-git-addressing-5-new-vulnerabilities/>
- NVD, CVE-2024-32002 (full list of fixed Git releases): <https://nvd.nist.gov/vuln/detail/CVE-2024-32002>
- Python Security Response Team, *Multiple CVEs affecting the tarfile module* (June 2025): <https://mail.python.org/archives/list/security-announce@python.org/thread/MAXIJJCUUMCL7ATZNDVEGGHUMQMUUKLG/>
- Red Hat Bugzilla 2370016, *Arbitrary writes via tarfile realpath overflow* (CVE-2025-4517): <https://bugzilla.redhat.com/show_bug.cgi?id=2370016>
- Python docs, *tarfile extraction filters*: <https://docs.python.org/3/library/tarfile.html#tarfile-extraction-filter>
- Go Blog, *Traversal-resistant file APIs* (`os.Root`): <https://go.dev/blog/osroot>
- `github.com/cyphar/filepath-securejoin` package documentation (`SecureJoin` is not race-safe; `OpenInRoot` since v0.3.0): <https://pkg.go.dev/github.com/cyphar/filepath-securejoin>
- nginx, `disable_symlinks` commit (2012): <https://nginx.googlesource.com/nginx/+/bd1e719bf9c4bc58076e7b52e87be645c9b803f5>
- Microsoft Security Response Center, *RedirectionGuard: Mitigating unsafe junction traversal in Windows* (June 2025): <https://www.microsoft.com/en-us/msrc/blog/2025/06/redirectionguard-mitigating-unsafe-junction-traversal-in-windows>
- Palo Alto Networks Unit 42, *Exploring Windows Redirection Trust Mitigation* (source for the 2019 hard-link change and the BlueHat IL 2020 preview): <https://unit42.paloaltonetworks.com/junctions-windows-redirection-trust-mitigation/>
- Google Project Zero, *symboliclink-testing-tools* (repository archived, read-only, since February 2024): <https://github.com/googleprojectzero/symboliclink-testing-tools>
