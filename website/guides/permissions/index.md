# Unix File Permissions: Index & History

> **Unix permissions guide** · **Index & history** · [Mode bits](mode-bits.md) · [Symbolic notation](symbolic-notation.md) · [Octal notation](octal-notation.md)

Every file on a Unix-like system (Linux, macOS, the BSDs, Solaris, AIX…) carries a small set of **mode bits** that decide who may read, write or execute it. People write those bits in two ways, **symbolic notation** (`rwxr-xr-x`, `chmod u+x`) and **octal notation** (`755`), and this guide explains all three and how they came to be.

## The guides

| File | Covers | Start here if you… |
|---|---|---|
| [**mode-bits.md**](mode-bits.md) | The 12 permission bits and 4 type bits, how the kernel picks user/group/other, `r`/`w`/`x` on files vs directories, setuid/setgid/sticky, the umask, ACLs and other layers | want to understand *what* permissions actually do |
| [**symbolic-notation.md**](symbolic-notation.md) | Reading `ls -l` strings (including `s S t T`), the full `chmod` symbolic grammar (`ugoa`, `+-=`, `rwxXst`), `X`, the umask trap, recipes | need to read a listing or make a targeted change |
| [**octal-notation.md**](octal-notation.md) | Digit values, the fourth digit, conversions, umask arithmetic, the GNU directory caveat, octal in languages and YAML, `find -perm`, a common-modes reference | want numbers: `chmod 640`, scripts, config files |

**Suggested reading order:** mode bits → symbolic → octal, though each file also stands on its own.

## One mode, three views

```
Mode bits (binary)     000 111 101 101
                        │   │   │   └─ other : r-x
                        │   │   └───── group : r-x
                        │   └───────── user  : rwx
                        └───────────── special: none

Symbolic (ls -l)       -rwxr-xr-x
Symbolic (chmod)       u=rwx,go=rx
Octal                  0755
```

---

## A short history of Unix mode bits

### Before Unix: Multics and the case for simplicity

Unix grew out of Bell Labs' experience with **Multics**, a large time-sharing system with a rich access-control-list model, but when Ken Thompson and Dennis Ritchie built Unix on a small DEC PDP-7 and then the PDP-11, they went the other way. They stored a handful of bits right in each file's inode, cheap to store and fast to check, and that trade-off of simple, fixed classes over flexible lists has shaped Unix permissions ever since.

### 1971: First Edition, six bits and two classes

The *Unix Programmer's Manual* dated November 3, 1971 documents `chmod` taking an **octal** mode from the very start, when there were only six bits and only two classes of user: the owner and everyone else.

| V1 octal | Meaning |
|:---:|---|
| `01` | write for non-owner |
| `02` | read for non-owner |
| `04` | write for owner |
| `10` | read for owner |
| `20` | executable (a single flag, shared by everyone) |
| `40` | set-UID |

- **There was no group class at all**, and "executable" was one bit for everyone.
- **Set-user-ID was already there**: Doug McIlroy's annotated history of the research editions notes that permissions and Ritchie's set-userid mechanism were both supported in v1.
- **The bits weren't yet in neat triplets**, but octal was already the notation, which reflects the DEC culture Unix grew up in, where octal was the everyday way to write machine values.
- **`ls -l` already printed a mode string**, the ancestor of today's `rwxr-xr-x`, made of flag letters, with `r` and `w` shown for the owner and for non-owners.

The Second Edition (June 1972) keeps the same six-bit layout, and so does the `chmod` system-call page dated March 1972 that the Third Edition manual (February 1973) still carries.

### 1973: Groups arrive, and the setuid patent

- **Fourth Edition (1973): group permissions appear**, and McIlroy records that groups arrived in v4, at the same time file sizes grew from 16 to 24 bits. With three classes of `rwx`, the mode became the 3×3 grid we still use, in which each class lined up with exactly one octal digit.
- **July 9, 1973:** Dennis Ritchie files a US patent application for the set-UID mechanism, titled *Protection of Data File Contents*; it was granted January 16, 1979 as US Patent 4,135,240 and assigned to Bell Telephone Laboratories.

### 1974–1975: The sticky bit and the modern 12-bit layout

- **The Fifth Edition (1974)** kernel already defines the **sticky bit** (`1000`), which most accounts date to that edition and the Sixth Edition manuals are the first to document, for shared ("pure") executables: it told the kernel to keep a program's text segment in swap space after it exited, so frequently used programs such as editors would start faster, and the usual account of the name is that the program "stuck around".
- **By the Sixth Edition era (1975)** `chmod` documents the layout that's still in use, the Fourth Edition's pages of August 1973 having already given every number but the sticky bit's, and apart from the meanings of the special bits its numbers are the ones you type today: `4000` set-user-ID, `2000` set-group-ID, `1000` sticky (settable only by the superuser at the time), then `0400` … `0001` for the nine `rwx` bits.

### 1979: Seventh Edition, symbolic chmod and the umask

Seventh Edition Unix (V7), the release McIlroy calls the last common ancestor of the many Unix variants, brought two lasting changes:

- **Symbolic modes for `chmod`:** before V7 the command only took octal, but it now accepted either an *absolute* octal mode or a *symbolic* one built from `who` (`u g o a`), `op` (`+ - =`) and `permission` letters. V7 also set the rule that leaving out `who` means "all, but respect the file-creation mask", which is still in POSIX today ([details](symbolic-notation.md#5-leaving-out-who-the-umask-trap)).
- **The `umask`** first appeared in V7, as both the `umask()` system call and the shell's `umask` command, and in a Unix that had grown up in a small, trusting computer-centre environment, the mask let each site, group or user choose restrictive defaults for new files ([details](mode-bits.md#7-default-modes-and-the-umask)).

**1980, System III:** the manual of AT&T's System III, dated 1980, documents the same absolute-or-symbolic `chmod`, with examples like `chmod o-w file` and `chmod +x file` that would look normal on any system today.

### 1980s: BSD reshapes the special bits

Berkeley's BSD line changed what the special bits *mean* on directories:

- **Sticky directories (4.3BSD, 1986):** BSD gave the sticky bit a second life as **restricted deletion** on a directory, under which only a file's owner, the directory's owner or root may remove or rename an entry. That made a world-writable `/tmp` (`1777`, `drwxrwxrwt`) safe to share, and it is now the main use of the bit almost everywhere.
- **Group inheritance:** BSD made new files take the **directory's group** instead of the creator's, and System V–derived systems later got the same behaviour on request by setting **setgid on a directory**, which is why `chmod 2775` is the standard recipe for shared project folders.
- **Capital `X`**, the conditional execute permission shown in 4.3BSD-era `chmod` documentation, grants execute only to directories and to files that already have an execute bit set, and is the basis of the `chmod -R u=rwX,go=rX` idiom.

### 1988–1992: POSIX standardizes it all

- **POSIX.1 (IEEE 1003.1, first published 1988)** standardized the programming interface: `stat()`, `chmod()`, `umask()` and the `S_IRUSR`… `S_IXOTH` constants, so code could test permission bits portably across Unix variants.
- **POSIX.2 (IEEE 1003.2-1992)** standardized the shell utilities, including `chmod`'s symbolic grammar (with `X` and the copy forms `g=u`) alongside numeric modes, which the standard's international edition of 1993, ISO/IEC 9945-2, listed as obsolescent.

### 1990s–2000s: ACLs, the standard that never was

The nine `rwx` bits can't express rules like "Alice and Bob may write, but nobody else in the group." The POSIX 1003.1e / 1003.2c working group tried to standardize **Access Control Lists**, along with auditing, capabilities and mandatory access control, but the scope proved too ambitious, and sponsorship was withdrawn in January 1998. The last draft (draft 17) was released publicly anyway and became the de facto basis for ACLs on Linux, the BSDs and others, while Solaris's ACLs follow an earlier draft, and by 2003 the Linux kernel supported ACLs on ext2, ext3, JFS, ReiserFS and XFS.

ACLs were bolted onto the classic model instead of replacing it: when a file has an ACL, the old group triplet becomes the ACL **mask**, and `ls -l` adds a `+` after the mode string. NFSv4, ZFS, macOS and Windows-compatible filesystems use a richer allow/deny ACL model on top of, or alongside, the mode bits.

### Today: an old model, hardened

The 12 permission bits a 1975 programmer would recognize are still the core of Unix access control, and what changed is mostly the edges:

- **Setuid** is ignored on interpreted scripts by Linux and most modern systems, and Linux **file capabilities** (`setcap`) let programs such as `ping` (on some distributions) get one specific privilege instead of full setuid-root.
- **Sticky on files** is gone, since Linux ignores it and OpenBSD and FreeBSD dropped the old swap-retention behaviour, while **sticky directories got stronger**, as Linux's `fs.protected_symlinks`, `fs.protected_regular` and `fs.protected_fifos` sysctls block classic `/tmp` attacks.
- **Mandatory locking** (System V's setgid-without-group-execute trick) was removed from Linux in kernel 5.15.
- **Other layers** sit on top: SELinux, AppArmor, immutable attributes and `nosuid`/`noexec` mounts.

The octal values (`4000`, `2000`, `1000`, `0400` … `0001`) have stayed the same for about fifty years, which is why `chmod 755` works the same on a Raspberry Pi, a Mac and a supercomputer.

---

## Timeline

| Year | Event |
|---|---|
| 1969 | Unix begins on a PDP-7 at Bell Labs |
| **1971** | First Edition manual (Nov 3): `chmod` takes an octal mode of six bits; owner/non-owner only; set-UID present |
| 1972 | Second Edition keeps the six-bit layout |
| **1973** | Fourth Edition adds **group** permissions; Ritchie files the set-UID patent (Jul 9) |
| **1974** | Fifth Edition kernel: **sticky bit** for shared executables (documented from the Sixth Edition) |
| 1975 | Sixth Edition era: modern layout documented (`4000` setuid, `2000` setgid, `1000` sticky, `0777` rwx) |
| **1979** | Seventh Edition: **symbolic `chmod` modes** and the **umask**; set-UID patent granted (Jan 16, US 4,135,240) |
| 1980 | System III's manual documents absolute-or-symbolic `chmod` |
| **1986** | 4.3BSD: **sticky directories** (restricted deletion); `X` permission in BSD `chmod` |
| 1988 | POSIX.1 standardizes `stat`/`chmod`/`umask` and the `S_I*` constants |
| **1992** | POSIX.2 standardizes the `chmod` utility and its symbolic grammar |
| **1998** | POSIX 1003.1e/1003.2c (ACLs and more) withdrawn; draft 17 becomes the de facto ACL model on Linux and the BSDs |
| 2003 | Linux ACLs available on ext2/ext3, JFS, ReiserFS and XFS |
| 2021 | Linux 5.15 removes System V mandatory locking |

---

## Glossary

| Term | Meaning |
|---|---|
| **Inode** | The on-disk record holding a file's metadata, including its mode, owner and group |
| **Mode / `st_mode`** | The field holding the file type (4 bits) and permission bits (12 bits) |
| **Class** | One of *user* (owner), *group* or *other*; exactly one applies to any access check |
| **Absolute mode** | A complete mode given as an octal number (`chmod 644`) |
| **Symbolic mode** | A change described with letters (`chmod go-w`) |
| **umask** | The per-process mask of bits to clear from newly created files |
| **setuid / setgid** | Special bits that make a program run as its file's owner or group; setgid on a directory means group inheritance |
| **Sticky bit** | On directories, restricted deletion; historically, "keep this program in swap" |
| **ACL** | Access Control List: per-user and per-group entries layered on top of the mode bits |
| **Effective UID/GID** | The identity the kernel uses for permission checks; setuid and setgid change it |

---

## Sources

Primary documents and references used for the history and verified behaviour:

- Thompson & Ritchie, *Unix Programmer's Manual*, First Edition (Nov 3, 1971): [Bell Labs archive](https://www.nokia.com/bell-labs/about/dennis-m-ritchie/1stEdman.html) · [chmod(1), First Edition](http://man.cat-v.org/unix-1st/1/chmod)
- [chmod(II), dated March 1972, in the Third Edition manual (1973)](http://squoze.net/UNIX/v3man/man2/chmod)
- M. Douglas McIlroy, [*A Research UNIX Reader: Annotated Excerpts from the Programmer's Manual, 1971–1986*](https://mcilroy.cs.dartmouth.edu/reader.pdf)
- [chmod(I), Sixth Edition / PWB](https://www.typewritten.org/Manual/TI/V6/1.3.1/manI/chmod.html) · [chmod(II), Sixth Edition](https://mail.typewritten.org/Manual/TI/V6/1.3.1/manII/chmod.html)
- [chmod(1), Seventh Edition](https://mail.typewritten.org/Manual/Bell/UNIX/V7/man1/chmod.html) · [umask(2), Seventh Edition](https://typewritten.org/Manual/Bell/UNIX/V7/man2/umask.html)
- [chmod(1), UNIX System III (1980)](https://typewritten.org/Manual/Bell/UNIX/SystemIII/man1/chmod.html)
- [chmod, Single UNIX Specification, Version 2](https://pubs.opengroup.org/onlinepubs/7908799/xcu/chmod.html) (numeric modes obsolescent in ISO/IEC 9945-2:1993)
- [chmod(1), 4.3BSD-derived system (1986)](https://typewritten.org/Manual/ISI/Duplix/4.1/man1/chmod.html)
- [US Patent 4,135,240, *Protection of data file contents*](https://uspto.report/patent/grant/4135240)
- [OpenBSD umask(2) history](https://man.openbsd.org/umask) · [NetBSD sticky(7)](https://man.netbsd.org/sticky.7)
- [POSIX chmod utility specification](https://man.archlinux.org/man/chmod.1p)
- Andreas Grünbacher, [*POSIX Access Control Lists on Linux*](https://www.usenix.org/legacy/event/usenix03/tech/freenix03/full_papers/gruenbacher/gruenbacher_html/index.html), USENIX 2003
- Wikipedia: [Sticky bit](https://en.wikipedia.org/wiki/Sticky_bit) · [Setuid](https://en.wikipedia.org/wiki/Setuid) · [Umask](https://en.wikipedia.org/wiki/Umask)
- [GNU coreutils: Structure of File Mode Bits](https://www.gnu.org/s/coreutils/manual/html_node/Mode-Structure.html)

> **A note on dates:** early Unix history is reconstructed from surviving manuals, and where sources conflict, this guide follows the primary manuals. Sources sometimes disagree by an edition: NetBSD's manual, for example, dates the sticky bit to V7, while most accounts credit V5, and the Sixth Edition manual already documents it.
