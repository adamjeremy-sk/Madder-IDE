# Symbolic Links: A History

> **Symbolic links guide** · [Overview](index.md) · [Fundamentals](fundamentals.md) · **History** · [Security](security.md)

This page traces the history of symbolic links, from Multics and MIT's time-sharing systems through Berkeley Unix, POSIX standardization and Plan 9's dissent to the security problems that followed. It also covers how Linux, Windows and macOS adapted the idea and how symlinks became infrastructure for deployment, packaging and containers.

---

## Contents

1. [Symlinks in 60 seconds](#1-symlinks-in-60-seconds)
2. [Before symlinks: hierarchies and hard links](#2-before-symlinks-hierarchies-and-hard-links)
3. [The MIT lineage (1960s–1970s)](#3-the-mit-lineage-1960s1970s)
4. [Minicomputers pick up the idea (1970s)](#4-minicomputers-pick-up-the-idea-1970s)
5. [Berkeley brings symlinks to Unix (1982–1983)](#5-berkeley-brings-symlinks-to-unix-19821983)
6. [Spreading, arguing and standardizing (1980s–2000s)](#6-spreading-arguing-and-standardizing-1980s2000s)
7. [The Plan 9 dissent](#7-the-plan-9-dissent)
8. [Linux: adoption, refinement and hardening](#8-linux-adoption-refinement-and-hardening)
9. [The security reckoning](#9-the-security-reckoning)
10. [Windows: from shortcuts to reparse points](#10-windows-from-shortcuts-to-reparse-points)
11. [Apple: aliases first, symlinks later](#11-apple-aliases-first-symlinks-later)
12. [Symlinks as infrastructure (2000s–today)](#12-symlinks-as-infrastructure-2000stoday)
13. [What's in a name?](#13-whats-in-a-name)
14. [Timeline](#14-timeline)
15. [Why the debate never ended](#15-why-the-debate-never-ended)
16. [References](#16-references)

---

## 1. Symlinks in 60 seconds

A **symbolic link** (**symlink**, **soft link**) is a file-system entry whose content is a **path**: when a program walks through it, the operating system substitutes that path and keeps resolving. Unlike a **hard link**, which is simply a second name for the same underlying file object (inode), a symlink:

- stores *where to look*, not *what it is*, so it is resolved fresh on every access;
- can point at directories and across file systems or disks;
- can point at something that doesn't exist (a **dangling** link);
- is a distinct object that programs can detect (`lstat`) and treat specially.

That combination of flexibility and indirection makes symlinks useful, and it is also why they have been argued about for forty years.

---

## 2. Before symlinks: hierarchies and hard links

### Hierarchical names

The idea that files live in a **tree of directories**, reached by a path like `/usr/lib/libc.a`, was popularized by **Multics**, the time-sharing system that MIT, Bell Labs and General Electric developed from 1965. Daley and Neumann's 1965 paper on its file system, *A General-Purpose File System for Secondary Storage*, already described **links**, directory entries that name another path rather than holding a file, so Multics links were symbolic in today's sense nearly two decades before Unix had them.

### Unix chose hard links

When Ken Thompson and Dennis Ritchie built Unix at Bell Labs from 1969 onward, they adopted the hierarchy but simplified the naming model: a Unix directory is just a table of **name → i-number** pairs, and the **inode** holds everything about the file except its name. A second name for the same file is therefore just a second directory entry with the same i-number, a **hard link**, made with the `link()` system call that existed from the earliest Unix editions.

Hard links are elegant, but they have three limitations:

- **They can't cross file systems**, because i-numbers are meaningful only within one file system.
- **They shouldn't point to directories**, because hard-linked directories turn the tree into a graph with cycles, which breaks `..`, confuses tools that walk the tree and makes reference counting unreliable. Early Unix allowed only the superuser to hard-link directories (`mkdir` itself was a privileged program that used `mknod` and `link` to make `.` and `..`), and later systems forbade it outright.
- **They can't refer to something that doesn't exist yet**, or to "whatever is at this path".

For more than a decade that was all Unix had, but as sites added disks and networks in the early 1980s, those limits started to matter.

---

## 3. The MIT lineage (1960s–1970s)

Symbolic linking grew up around MIT's time-sharing projects:

- **CTSS** (Compatible Time-Sharing System) on the IBM 7090/7094 is reported to have supported files linked by name as early as 1963.
- **Multics** (described in 1965, first booted on the GE-645 in December 1967 and in service at MIT from October 1969) made links a standard directory-entry type.
- **ITS** (the Incompatible Timesharing System on the PDP-10) documents links in its 1969 reference manual, although the 1968 edition doesn't mention them.
- **MagicSix**, an MIT system for Interdata/Perkin-Elmer 32-bit machines, also had them.

Writing in 1984, Charles Frankston remarked that symbolic links had seemed like an MIT secret, found only in Multics and MIT's own ITS and MagicSix until Berkeley put them into 4.2BSD, a fair summary of the state of things on the eve of their adoption in Unix.

---

## 4. Minicomputers pick up the idea (1970s)

By the end of the 1970s, symbolic links had escaped MIT: Data General's **RDOS** supported "link entries", directory entries that name another file, as its 1979 reference manual documents. Such systems mattered mostly as evidence that the idea was practical on modest hardware, but the decisive move came from Berkeley.

---

## 5. Berkeley brings symlinks to Unix (1982–1983)

### The Fast File System

At UC Berkeley, the Computer Systems Research Group was rebuilding Unix's storage layer, and McKusick, Joy, Leffler and Fabry described the result, the **Berkeley Fast File System (FFS)**, in *A Fast File System for UNIX* (1984). Alongside its performance work, the paper lists functional enhancements, among them symbolic links, which the authors justify by exactly the hard-link limits above (hard links can't span physical file systems and offer no way to link between machines) and describe as similar to the scheme used by **Multics**.

### Implementation

The BSD design was simple and has barely changed since:

- A symlink is **a file whose contents are a pathname**, marked with a distinct file type, which the kernel reads during lookup and splices into the rest of the path being resolved, with a limit on the number of links followed to protect against loops.
- An **absolute** target restarts resolution at the root, while a **relative** one is interpreted relative to the directory containing the link.
- New system calls appeared around it: `symlink()` to create, `readlink()` to read the stored path, and `lstat()` to get information about the link itself rather than its target.

### Dates

Symlinks appeared in Berkeley's interim releases during 1982: Bill Joy and Sam Leffler's notes for **4.1a BSD** (April 1982) list symbolic links among its new features, and the 4.1c source on the CSRG archive includes a `symlink.c` dated December 1982. They reached most Unix users with **4.2BSD in August 1983**, the release that also introduced `mkdir()`, `rmdir()` and **`rename()`** as real system calls. The atomic replacement that `rename()` performs later became the standard way to swap a symlink without any gap.

From the beginning, BSD's symlinks solved an **administrative** problem, letting a growing site spread files across disks and machines while keeping paths stable; the paper that introduced them makes that case alone and says nothing about security.

---

## 6. Spreading, arguing and standardizing (1980s–2000s)

### Adoption

Because BSD code was the basis for so many commercial and research systems, symlinks spread quickly:

- **SunOS**, **Ultrix** and other BSD-derived Unixes had them from their 4.2BSD base, and Bell Labs' **Eighth Edition Research Unix** (1985), built on 4.1cBSD code, included them too.
- **AT&T System V** held out longest, acquiring symlinks with **SVR4** (1988–89), the release that merged in large parts of BSD and SunOS.

### The `..` argument

Almost immediately, users ran into the property that still causes the most confusion: with symlinks to directories the tree is no longer a tree, so **`..` becomes ambiguous**. The kernel's `..` always means the *physical* parent of the real directory, so if you `cd` through a link and then `cd ..`, you might end up somewhere you never were.

A 1987 Usenet thread on `comp.unix.wizards`, bluntly titled "symbolic links are a botch", showed `pwd` and `/bin/pwd` disagreeing under BSD and argued about whether `..` should mean "back" (the way you came) or "up" (the real parent). One reply pointed out that the kernel doesn't record how you arrived in a directory, so it can't walk back the way you came.

Shells responded by hiding the problem: the **Korn shell** kept its own **logical** record of the current path and processed `cd ..` as string manipulation, using hints like `$PWD`. Bash and POSIX `sh` later adopted the same idea, and POSIX `cd` defaults to logical mode (`-L`), with `-P` for the physical view. The fix was cosmetic, because the shell's string and the kernel's reality can still disagree, which is why `pwd -L` and `pwd -P` both exist today (the [Fundamentals](fundamentals.md#6-the--problem-logical-vs-physical-paths) page compares the two).

### Standardization

The first POSIX standards (1988/1990) didn't include symlinks, and X/Open added them first: from 1994, the **Single UNIX Specification** required `symlink()`, `readlink()` and `lstat()`, and they became part of the core standard when POSIX and the Single UNIX Specification merged as **POSIX.1-2001**. For loop handling, POSIX sets only a minimum: `_POSIX_SYMLOOP_MAX` is 8.

**POSIX.1-2008** standardized the descriptor-relative "`*at()`" family (`openat`, `fstatat`, `readlinkat`, `symlinkat`, `unlinkat`, …), which Solaris had pioneered and Linux had added in 2.6.16 (2006), together with **`O_NOFOLLOW`**, originally a FreeBSD extension that Linux had adopted in 2.1.126. Both additions, driven largely by the security problems described below, let programs operate relative to a directory they've already opened and refuse to follow a link at the last step.

---

## 7. The Plan 9 dissent

Bell Labs' successor to Unix, **Plan 9**, took a deliberate stand: **it has no symbolic links**, and it obtains the flexibility they provide through per-process **namespaces** built with `bind` and `mount`. Each process assembles its own view of the file tree, so "making `/bin` contain the right binaries for this CPU" is done by binding directories together rather than by planting links.

In *Lexical File Names in Plan 9, or Getting Dot-Dot Right*, published at the USENIX Annual Technical Conference in 2000, Rob Pike argued, in paraphrase:

- Symlinks turned Unix's hierarchy into a non-hierarchical graph in which one file can have many valid path names, an ambiguity that breaks the meaning of `..`.
- Some shells work hard to present a consistent picture, while other programs and the kernel itself do nothing, so different tools give different answers about where you are.
- Plan 9's binds create a similar ambiguity, so Plan 9 changed its kernel to record an accurate name for every open file and working directory, combining lexical processing of `..` with file-system operations.
- Pike accepted that symlinks are here to stay and suggested Unix would benefit from a reliable way to recover the name of an open file or directory.

The idea of evaluating `..` lexically still comes up in Linux circles. On the Unix Heritage Society list in 2021, Ted Ts'o observed that Linux already has many of the building blocks (bind mounts, dentries) but questioned whether lexical `..` could be added without breaking four decades of compatibility expectations. The disagreement is less about whether symlinks are messy, which neither Pike nor Ts'o disputes, than about whether the mess can be removed without breaking everything built on it.

Go's `path/filepath.Clean` documentation points to Pike's paper as the basis for its purely lexical cleaning rules, and a 2012 Go issue (#4382) records the consequence: on a Unix system with symlinks, lexical cleaning can give a different answer from the kernel.

---

## 8. Linux: adoption, refinement and hardening

Linux supported symlinks from its early 1990s releases, following BSD semantics, and its contributions since then have mostly been refinements and, increasingly, defenses.

- **Fast symlinks (ext2):** ext2, and later ext3 and ext4, store a link's target directly in the inode when it's shorter than 60 bytes, using the space normally reserved for block pointers, so most links cost no extra disk block.
- **Magic links in `/proc`:** Entries like `/proc/self/exe`, `/proc/<pid>/cwd` and `/proc/<pid>/fd/N` look like symlinks but resolve straight to kernel objects, even deleted or unreachable ones; they're enormously useful for introspection and turned out to be a recurring source of container escapes.
- **`O_NOFOLLOW` (Linux 2.1.126)** and the **`*at()` family (Linux 2.6.16, 2006)** made link-safe file handling possible without kernel patches.
- **Path-walk limits:** Before 2.6.18 the kernel allowed only 5 levels of nested link resolution, which 2.6.18 raised to 8, and Linux 4.2 rewrote path lookup without recursion, leaving a single limit of **40 symlinks per pathname**.
- **Link restrictions (Linux 3.6, 2012):** After years of patches carried by Openwall and grsecurity, upstream proposals from Kees Cook going back to 2010, and discussion on Linux lists dating from at least 1996, mainline Linux added `fs.protected_symlinks` and `fs.protected_hardlinks`. With these on, the kernel won't follow a symlink in a sticky, world-writable directory like `/tmp` unless the follower or the directory's owner owns the link, which shut down a whole class of `/tmp` attacks; most distributions enable both settings by default.
- **`fs.protected_regular` and `fs.protected_fifos` (Linux 4.19, 2018)** extended the idea to opening existing files and FIFOs with `O_CREAT` in sticky directories.
- **`openat2()` (Linux 5.6, 2020):** Developed by Aleksa Sarai, largely to fix the container-runtime vulnerabilities described below, `openat2()` lets the caller control resolution of *every* path component with flags such as `RESOLVE_NO_SYMLINKS`, `RESOLVE_NO_MAGICLINKS`, `RESOLVE_BENEATH` (refuse to escape the starting directory, modeled on FreeBSD's `O_BENEATH`) and `RESOLVE_IN_ROOT` (treat the starting directory as `/`, like a per-call chroot).

---

## 9. The security reckoning

Symlinks were designed for administrators, but in practice attackers found them first, always exploiting the same pattern, a **TOCTOU** (time-of-check-to-time-of-use) race: a privileged program **checks** a path and then **uses** it, and between the two an unprivileged user swaps in a symlink pointing somewhere sensitive.

- Through the 1990s, `/tmp` races were a staple of Unix privilege escalation: a root-owned program creates `/tmp/something` with a predictable name, an attacker pre-creates it as a link to `/etc/passwd`, and the program overwrites the wrong file.
- In 1996, **Matt Bishop and Michael Dilger** published *Checking for Race Conditions in File Accesses*, formalizing "TOCTTOU binding flaws" (a name's binding to an object changing between references) and building a tool that turned up a previously unknown race in a widely used program.
- Academic work in 2004–2005 showed how hard these races are to fix in userspace: Dean and Hu proposed a probabilistic defense for the `access()`/`open()` race, and Borisov, Johnson, Sastry and Wagner broke it. Their **filesystem mazes**, deep chains of directories and links, slow the victim's path lookup enough that the attack succeeded more than 90% of the time on every system tested.
- By September 2007, the US National Vulnerability Database listed about **450** vulnerabilities described as symlink attacks, according to a FAST '08 paper by Tsafrir and colleagues.

The industry's responses arrived in layers: `O_NOFOLLOW`, `O_EXCL`, `mkstemp()`, per-user temporary directories, Linux's link restrictions (2012), `openat2()` (2020), Windows' redirection mitigations (2019–2025), and language-level APIs like Python's fd-based `shutil.rmtree` (2012) and Go's `os.Root` (2025). Yet the bugs kept appearing in new places: container runtimes (Docker's `docker cp` in 2019, runc in 2021 and again in 2025), standard libraries (Rust's `remove_dir_all` in 2022), Git (2024) and archive extractors (Python's `tarfile`, 2025), which the [Security](security.md#6-case-studies) page covers in detail.

---

## 10. Windows: from shortcuts to reparse points

Windows came to links from a different direction.

- **Object Manager symbolic links (Windows NT, 1993):** Inside the NT kernel, names like `C:` are themselves symbolic-link objects in the Object Manager namespace, pointing to device paths such as `\Device\HarddiskVolume1`. These aren't file-system links, but they established the concept deep in the operating system, and much later security researchers found ways to abuse them alongside file-system links.
- **Shortcuts (Windows 95, 1995):** `.lnk` files are shell-level pointers, data files containing a path plus metadata that only Explorer and the shell APIs resolve, so they're convenient for users but invisible to ordinary programs.
- **Reparse points (Windows 2000, NTFS 3.0):** NTFS gained a general mechanism for attaching tagged data to a file or directory that causes the I/O manager to reparse the path, and it shipped with two link-like uses, **junctions** (directory → absolute local path) and **volume mount points**. Windows 2000 itself included no tool for making junctions, so you needed `linkd` from the Resource Kit or Mark Russinovich's free Sysinternals **Junction** utility.
- **True symbolic links (Windows Vista, 2006–07):** NTFS symbolic links arrived with the `mklink` command and the `CreateSymbolicLink` API and, unlike junctions, can point to files, relative paths and network (UNC) paths. Citing security concerns, Microsoft made creating them a privilege (`SeCreateSymbolicLinkPrivilege`) that only administrators hold by default, on the theory that many existing applications weren't written to expect links. Vista also used junctions heavily for compatibility, leaving entries like `C:\Documents and Settings` pointing to the new `C:\Users` layout. Unlike Unix links, Windows links are **typed**: each is either a file link or a directory link.
- **Unprivileged symlinks with Developer Mode (Windows 10 1703, 2017):** Announced in December 2016 and shipped in the Creators Update, this change let any user create symlinks without elevation, provided Developer Mode is on and the program passes a new flag (`SYMBOLIC_LINK_FLAG_ALLOW_UNPRIVILEGED_CREATE`). The motivation was developer tooling such as Git, npm and other cross-platform tools that assume symlinks work.
- **Mitigations against redirection attacks (2019–2025):** File-system redirection through hard links, junctions and mount points, popularized by researchers such as James Forshaw of Google Project Zero, became a leading Windows privilege-escalation technique. In 2019 Microsoft began requiring write access to a hard link's target, and at BlueHat IL 2020 it announced a "redirection trust" mitigation that marks junctions created by non-administrators so that privileged processes can refuse to follow them. In 2025, Microsoft's security team described **RedirectionGuard** in Windows 11, a process mitigation policy that blocks traversal of junctions created by non-admin users when the process has opted in.

---

## 11. Apple: aliases first, symlinks later

The classic Mac OS had no command line and no Unix heritage, so it went its own way.

- **Aliases (System 7, May 1991):** Finder aliases store a path *and* a unique file ID plus volume information, so an alias still finds its target after the target moves within the same volume. That made them friendlier than symlinks for users who drag folders around, but they're opaque to any program that doesn't use Apple's APIs.
- **Mac OS X (2001)** brought a BSD userland and, with it, real Unix **symlinks and hard links** alongside aliases, which since Mac OS X 10.2 try the stored path first, like a symlink, and fall back to the file ID.
- **Directory hard links (Mac OS X 10.5, 2007)** were added to HFS+ specifically so that **Time Machine** could build cheap snapshot trees, a rare deliberate exception to the "no directory hard links" rule.
- **Bookmarks** became the modern API form of aliases (including security-scoped bookmarks for sandboxed apps).
- **APFS (2017)** supports symlinks and file hard links but **dropped directory hard links**.
- **Firmlinks (macOS Catalina, 2019):** When Apple split the operating system into a read-only system volume and a writable data volume, it joined them with **firmlinks**, a new, system-defined, bidirectional link type. Because `/` became read-only, users who need top-level links declare them in `/etc/synthetic.conf` for the system to create at boot.

---

## 12. Symlinks as infrastructure (2000s–today)

Over the last two decades, symlinks went from a convenience to a load-bearing part of how software is built and shipped:

- **Version control:** Git (2005) stores a symlink as a blob holding the target path, with a special file mode (`120000`), so repositories can carry links across machines, which brought new cross-platform problems and several security vulnerabilities.
- **Atomic deployment:** The `releases/` + `current` pattern popularized by Capistrano in Ruby circles relies on swapping a link with `rename()`. Kubernetes uses the same technique for ConfigMap and Secret volumes, swapping a `..data` link to a new timestamped directory so that readers never see a half-updated set of files.
- **Merged `/usr` (2012 onward):** Fedora 17 moved `/bin`, `/sbin` and `/lib` into `/usr` and left symlinks behind, and most major distributions followed over the next decade.
- **Package and environment managers:** Nix (2003) builds user profiles and whole systems as trees of links into an immutable store, Homebrew (2009) links into versioned "Cellar" directories, pnpm (2016) builds `node_modules` from links into a content-addressed store, and Python's `venv` links to the base interpreter.
- **Containers:** Container images are full of symlinks (`/bin -> usr/bin`, `/etc/alternatives`, …), and container runtimes must resolve paths *inside* a root controlled by a potentially hostile image. That turned symlink handling into a core security problem for Docker, runc and Kubernetes and drove the kernel's `openat2()` and libraries like **libpathrs** and Go's **filepath-securejoin**.
- **Language runtimes catch up:** Python made `shutil.rmtree` fd-based and resistant to symlink attacks in 3.3 (2012), Rust fixed `std::fs::remove_dir_all` in 2022, and Go 1.24 (2025) introduced `os.Root` for traversal-resistant file access.

---

## 13. What's in a name?

- **"Link"** is the Multics term, which Unix used for what we now call hard links because for over a decade that was the only kind.
- **"Symbolic link"** was already in MIT's ITS manual by 1969 and became the standard Unix term through BSD: the link holds a *symbolic* name (a path) rather than a direct reference.
- **"Hard link"** came into common use as the counterpart, once there were two kinds to tell apart.
- **"Soft link"** is the informal opposite of "hard link", widely used but less common in official documentation.
- **"Symlink"** is the everyday shortening, matching the name of the `symlink()` system call.
- Windows adds **junction**, **reparse point**, **mount point** and **shortcut**; macOS adds **alias**, **bookmark** and **firmlink**; and Linux's `/proc` adds **magic link**.

---

## 14. Timeline

| Year | Event |
|---|---|
| 1963 | CTSS reportedly supports files linked by name |
| 1965 | Daley & Neumann's Multics file-system paper describes links |
| 1967 | Multics first boots on the GE-645 (in service at MIT from 1969) |
| 1969 | ITS reference manual documents links; Unix development begins at Bell Labs (hard links only) |
| ~1979 | Data General's RDOS documents link entries |
| 1982 | Symlinks appear in Berkeley's interim 4.1a BSD release (April 1982) |
| 1983 | 4.2BSD ships symlinks, the Fast File System, and `rename()` |
| 1984 | *A Fast File System for UNIX* paper explains symlinks' motivation, citing Multics |
| 1985 | Eighth Edition Research Unix includes symlinks |
| 1987 | "Symbolic links are a botch" debate on Usenet over `..` semantics |
| 1988–89 | System V Release 4 brings symlinks to System V |
| 1991 | Apple System 7 introduces Finder aliases |
| 1993 | Windows NT ships with Object Manager symbolic links; ext2 file system released |
| 1995 | Windows 95 introduces `.lnk` shortcuts |
| 1996 | Bishop & Dilger publish *Checking for Race Conditions in File Accesses* |
| 2000 | Windows 2000 / NTFS 3.0: reparse points, junctions, volume mount points; Pike publishes *Getting Dot-Dot Right* |
| 2001 | POSIX.1-2001 (merged with the Single UNIX Specification) includes symlinks; Mac OS X brings BSD symlinks to the Mac |
| 2005 | Borisov et al. show filesystem mazes win TOCTOU races reliably; Git stores symlinks natively |
| 2006 | Linux 2.6.16 adds the `*at()` system calls |
| 2006–07 | Windows Vista adds NTFS symbolic links and `mklink` (privileged by default) |
| 2007 | ~450 symlink-attack vulnerabilities in NVD (per Tsafrir et al., 2008) |
| 2008 | POSIX.1-2008 standardizes `*at()` calls and `O_NOFOLLOW` |
| 2012 | Linux 3.6 adds `protected_symlinks`/`protected_hardlinks`; Python 3.3 ships fd-based `rmtree`; Fedora 17 merges `/usr` |
| 2015 | Linux 4.2 makes path walking non-recursive (40-link limit remains) |
| 2017 | Windows 10 1703 allows unprivileged symlinks in Developer Mode; APFS drops directory hard links |
| 2018 | Linux 4.19 adds `protected_regular`/`protected_fifos` |
| 2019 | Docker `docker cp` symlink-exchange race (CVE-2018-15664) disclosed; Windows requires write access for hard-link targets; macOS Catalina introduces firmlinks |
| 2020 | Linux 5.6 adds `openat2()` with `RESOLVE_*` flags; Microsoft announces redirection-trust mitigation |
| 2021 | runc symlink-exchange mount race (CVE-2021-30465) |
| 2022 | Rust `remove_dir_all` symlink race (CVE-2022-21658) |
| 2024 | Git symlink and case-insensitivity remote code execution (CVE-2024-32002) |
| 2025 | Go 1.24 adds `os.Root`; Microsoft details RedirectionGuard; Python `tarfile` filter bypasses involving links; runc container-escape races (CVE-2025-31133, CVE-2025-52565) |

---

## 15. Why the debate never ended

Symlinks persist because they solve real problems with almost no machinery (a few dozen bytes on disk and a small change to path lookup), letting administrators reorganize storage without breaking paths and packagers publish versions atomically while every program benefits without being rewritten.

Their costs come from the same source: because a symlink is just a path resolved *later*, by *whoever* walks through it, the meaning of a name depends on **when** you look and on **what else has changed**, which is why:

- `..` and `pwd` give different answers depending on who you ask;
- tools disagree about whether to follow;
- privileged programs can be tricked into acting on the wrong file;
- each new layer of the stack (shells, languages, archives, containers, version control) has to learn the same lessons again.

The modern consensus, visible in `openat2()`, `os.Root`, RedirectionGuard and libpathrs, is to keep symlinks but let programs **say exactly how much indirection they're willing to accept** for each operation. Multics introduced links as a flexible naming tool, and sixty years later much of the engineering work consists of putting limits on that flexibility.

---

## 16. References

- R. C. Daley and P. G. Neumann, *A General-Purpose File System for Secondary Storage*, AFIPS Fall Joint Computer Conference, 1965: <https://multicians.org/fjcc4.html>
- Multicians, history of the Multics project (first bootload on the GE-645 in December 1967; service at MIT from October 1969): <https://multicians.org/history.html>
- F. J. Corbató et al., *The Compatible Time-Sharing System: A Programmer's Guide*, MIT Press, 1963 (LINK command): <https://www.ibiblio.org/apollo/Documents/CTSS_ProgrammersGuide.pdf>
- D. Eastlake et al., *ITS 1.5 Reference Manual*, MIT AI Memo 161A, July 1969 (§3.1.1.1 "Links"): <https://ftp.mirrorservice.org/sites/www.bitsavers.org/pdf/mit/ai/ai_600dpi/AI_161A_ITS_1.5_Reference_Manual_Jul1969.pdf>
- C. Frankston, *The Amber Operating System*, MIT thesis, May 1984: <https://www.mit.edu/~cbf/thesis.htm>
- Computer History Wiki, *Symbolic link* (history notes including ITS, Multics, CTSS, and the 1984 Frankston remark): <https://gunkies.org/wiki/Symbolic_link>
- Data General, *RDOS Reference Manual*, March 1979, pages 2-11 to 2-12 ("link entries")
- W. Joy and S. Leffler, *Surviving with 4.1a bsd* (release notes, April 1982): <https://raw.githubusercontent.com/dspinellis/unix-history-repo/BSD-4_1c_2/usr/man/man0/changes.4-82>
- M. K. McKusick, W. N. Joy, S. J. Leffler, R. S. Fabry, *A Fast File System for UNIX*, ACM TOCS, vol. 2, no. 3, August 1984 (FreeBSD `share/doc/smm/05.fastfs`): <https://dsf.berkeley.edu/cs262/FFS.pdf>
- The Unix Heritage Society mailing list, *The origin of /home* (Sept 2018), on symlinks in 4.1c/4.2BSD: <https://www.tuhs.org/pipermail/tuhs/2018-September/016551.html>
- `comp.unix.wizards`, *symbolic links are a botch* (June 1987): <https://groups.google.com/g/comp.unix.wizards/c/rkPBbdTELl0>
- R. Pike, *Lexical File Names in Plan 9, or Getting Dot-Dot Right*, USENIX ATC 2000: <https://www.usenix.org/legacy/event/usenix2000/general/full_papers/pikelex/pikelex.pdf>
- T. Ts'o, post to The Unix Heritage Society mailing list (31 December 2021): <https://www.tuhs.org/pipermail/tuhs/2021-December/024955.html>
- Go issue #4382, *path/filepath: confusion about semantics of Clean vs Dot-Dot* (2012): <https://github.com/golang/go/issues/4382>
- R. Card, T. Ts'o, S. Tweedie, *Design and Implementation of the Second Extended Filesystem*: <https://web.mit.edu/tytso/www/linux/ext2intro.html>
- M. Bishop and M. Dilger, *Checking for Race Conditions in File Accesses*, Computing Systems 9(2), 1996: <https://www.usenix.org/legacy/publications/compsystems/1996/spr_bishop.pdf>
- N. Borisov, R. Johnson, N. Sastry, D. Wagner, *Fixing Races for Fun and Profit: How to Abuse atime*, USENIX Security 2005: <https://www.usenix.org/conference/14th-usenix-security-symposium/fixing-races-fun-and-profit-how-abuse-atime> (paper, with all four authors: <https://www.usenix.org/legacy/event/sec05/tech/full_papers/borisov/borisov.pdf>)
- D. Tsafrir, T. Hertz, D. Wagner, D. Da Silva, *Portably Solving File TOCTTOU Races with Hardness Amplification*, FAST 2008: <https://www.usenix.org/legacy/event/fast08/tech/full_papers/tsafrir/tsafrir_html/index.html>
- Linux `path_resolution(7)`, `openat2(2)` and `open(2)` manual pages (the last covers the history of `O_NOFOLLOW` and `openat()`): <https://man7.org/linux/man-pages/man7/path_resolution.7.html>, <https://man7.org/linux/man-pages/man2/openat2.2.html>, <https://man7.org/linux/man-pages/man2/open.2.html>
- K. Cook, *fs: symlink restrictions on sticky directories* (RFC, LKML, November 2011): <https://lwn.net/Articles/468215/>; merged as *fs: add link restrictions* (commit 800179c9b8a1, Linux 3.6, 2012): <https://github.com/torvalds/linux/commit/800179c9b8a1e796e441674776d11cd4c05d61d7>
- Microsoft, *Reparse Points* (Win32 documentation): <https://learn.microsoft.com/windows/win32/fileio/reparse-points>
- Microsoft, *Symbolic Links* (Win32 documentation): <https://learn.microsoft.com/windows/win32/fileio/symbolic-links>
- Microsoft, *mklink* (Windows commands reference): <https://learn.microsoft.com/windows-server/administration/windows-commands/mklink>
- M. Russinovich, *Inside the Windows Vista Kernel: Part 1*, TechNet Magazine, February 2007: <https://learn.microsoft.com/en-us/previous-versions/technet-magazine/cc162494(v=msdn.10)>
- Sysinternals, *Junction*: <https://learn.microsoft.com/sysinternals/downloads/junction>
- Windows Developer Blog, *Symlinks in Windows 10!* (2016): <https://blogs.windows.com/windowsdeveloper/2016/12/02/symlinks-windows-10/>
- Palo Alto Networks Unit 42, *Why Are My Junctions Not Followed? Exploring Windows Redirection Trust Mitigation*: <https://unit42.paloaltonetworks.com/junctions-windows-redirection-trust-mitigation/>
- Microsoft Security Response Center, *RedirectionGuard: Mitigating unsafe junction traversal in Windows* (June 2025): <https://www.microsoft.com/en-us/msrc/blog/2025/06/redirectionguard-mitigating-unsafe-junction-traversal-in-windows>
- Howard Oakley, *A brief history of the Finder Alias* (2024): <https://eclecticlight.co/2024/08/24/a-brief-history-of-the-finder-alias/>
- Apple, *Aliases and Symbolic Links* (File System Overview): <https://developer.apple.com/library/archive/documentation/MacOSX/Conceptual/BPFileSystem/Articles/Aliases.html>
- Go Blog, *Traversal-resistant file APIs* (2025): <https://go.dev/blog/osroot>
