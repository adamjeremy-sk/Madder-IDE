# Mode Bits

> **Unix permissions guide** · [Index & history](index.md) · **Mode bits** · [Symbolic notation](symbolic-notation.md) · [Octal notation](octal-notation.md)

Mode bits are the small set of flags stored with every file on a Unix-like system that say what kind of file it is and who may read, write, or execute it. Since symbolic notation (`rwxr-xr-x`, `u+x`) and octal notation (`755`) are just two ways of writing the same bits, this page covers the bits themselves: what each one does, how the kernel uses them, and the details that trip people up.

## Contents

1. [What a "mode" is](#1-what-a-mode-is)
2. [The 12 permission bits](#2-the-12-permission-bits)
3. [The file-type bits](#3-the-file-type-bits)
4. [User, group, other: how one class is chosen](#4-user-group-other-how-one-class-is-chosen)
5. [What r, w and x mean on files and on directories](#5-what-r-w-and-x-mean-on-files-and-on-directories)
6. [The special bits: setuid, setgid, sticky](#6-the-special-bits-setuid-setgid-sticky)
7. [Default modes and the umask](#7-default-modes-and-the-umask)
8. [Who can change mode bits](#8-who-can-change-mode-bits)
9. [What can override mode bits](#9-what-can-override-mode-bits)
10. [Inspecting mode bits](#10-inspecting-mode-bits)
11. [Quick reference](#11-quick-reference)

---

## 1. What a "mode" is

Every file (strictly, every *inode*) has a **mode** field, which the `stat()` system call returns as `st_mode` and which virtually every Unix-like system lays out in 16 bits:

```
bit    15 14 13 12 | 11 10  9 |  8  7  6 |  5  4  3 |  2  1  0
       -file type- |  s  s  t |  r  w  x |  r  w  x |  r  w  x
                   | special  |   user   |  group   |  other
```

- The **top 4 bits** say what kind of object it is (regular file, directory, symlink, and so on), and they are set when the file is created and never change.
- The **bottom 12 bits** are the permission bits, 3 special bits plus 9 access bits (read/write/execute for three classes of users), and `chmod` ("change mode") changes only these 12 bits and never the file type.

For example, a regular file with permissions `rw-r--r--` has an `st_mode` of `0100644` in octal, in which the `0100000` part means "regular file" and `0644` holds the permissions, and Python shows this value as `0o100644` and GNU `stat -c %f` shows it in hexadecimal (`81a4`).

---

## 2. The 12 permission bits

| Bit | Octal | C constant | Shown in `ls -l` as | Meaning |
|---:|---:|---|---|---|
| 11 | `4000` | `S_ISUID` | `s`/`S` in the user execute slot | **set-user-ID** |
| 10 | `2000` | `S_ISGID` | `s`/`S` in the group execute slot | **set-group-ID** |
| 9 | `1000` | `S_ISVTX` | `t`/`T` in the other execute slot | **sticky** |
| 8 | `0400` | `S_IRUSR` | `r` (position 2) | user (owner) may read |
| 7 | `0200` | `S_IWUSR` | `w` (position 3) | user may write |
| 6 | `0100` | `S_IXUSR` | `x` (position 4) | user may execute / search |
| 5 | `0040` | `S_IRGRP` | `r` (position 5) | group may read |
| 4 | `0020` | `S_IWGRP` | `w` (position 6) | group may write |
| 3 | `0010` | `S_IXGRP` | `x` (position 7) | group may execute / search |
| 2 | `0004` | `S_IROTH` | `r` (position 8) | others may read |
| 1 | `0002` | `S_IWOTH` | `w` (position 9) | others may write |
| 0 | `0001` | `S_IXOTH` | `x` (position 10) | others may execute / search |

The convenience masks are `S_IRWXU` = `0700`, `S_IRWXG` = `0070` and `S_IRWXO` = `0007`, and because the access bits come in three groups of three, each fitting exactly into one octal digit, octal has been the standard numeric notation since the early days of Unix (see [Octal notation](octal-notation.md)).

---

## 3. The file-type bits

The file type sits in the bits covered by `S_IFMT` (`0170000`):

| Type | Octal value | Constant | Test macro | `ls -l` character |
|---|---:|---|---|:---:|
| Socket | `0140000` | `S_IFSOCK` | `S_ISSOCK(m)` | `s` |
| Symbolic link | `0120000` | `S_IFLNK` | `S_ISLNK(m)` | `l` |
| Regular file | `0100000` | `S_IFREG` | `S_ISREG(m)` | `-` |
| Block device | `0060000` | `S_IFBLK` | `S_ISBLK(m)` | `b` |
| Directory | `0040000` | `S_IFDIR` | `S_ISDIR(m)` | `d` |
| Character device | `0020000` | `S_IFCHR` | `S_ISCHR(m)` | `c` |
| FIFO (named pipe) | `0010000` | `S_IFIFO` | `S_ISFIFO(m)` | `p` |

POSIX fixes the octal values of the permission bits, and the file-type values above are a near-universal convention, but portable code should still test types with the `S_ISxxx()` macros rather than comparing numbers.

You'll see these full values in places like Git, which records file modes such as `100644` (normal file), `100755` (executable file), `120000` (symlink) and `040000` (tree/directory).

---

## 4. User, group, other: how one class is chosen

When a process tries to open a file, the kernel picks **exactly one** class of permission bits to check:

1. If the process's effective user ID is the file's **owner**, it uses the **user** bits only.
2. Otherwise, if the process's effective group ID or any of its supplementary groups matches the file's **group**, it uses the **group** bits only.
3. Otherwise it uses the **other** bits.

**Checking stops at the first match and never falls through to the next class**, so a file with mode `---rwxrwx` (`077`) can't be read by its own owner, even though everyone else can:

```console
alice$ cd /tmp
alice$ echo hi > own.txt && chmod 077 own.txt
alice$ cat own.txt
cat: own.txt: Permission denied
bob$ cat /tmp/own.txt
hi
```

(The owner can still fix this with `chmod`, because changing the mode depends on ownership, not on the mode bits.)

**The superuser** (root, or a process with `CAP_DAC_OVERRIDE` on Linux) skips the read and write checks entirely and can search any directory, but to execute a regular file even root needs at least one execute bit set somewhere in the mode.

When a file has POSIX ACLs, the group triplet takes on a different job: it becomes the **mask**, the upper limit on what any named user or group entry can grant.

---

## 5. What r, w and x mean on files and on directories

The same three letters mean different things depending on the kind of object.

| Bit | On a regular file | On a directory |
|---|---|---|
| `r` | Read the contents | **List** the names in it (`readdir`) |
| `w` | Change the contents (write, truncate) | **Create, delete and rename** entries in it. This only works together with `x`. |
| `x` | Run it as a program | **Search** (traverse) it: reach entries by name, `cd` into it, `stat` what's inside |

### Files

- **Write permission does not control deletion:** deleting or renaming a file changes its *directory*, so the directory's permissions decide it, not the file's.
- **Scripts need `r` and `x`**, because the interpreter has to read the script, whereas a compiled binary can be executed with `x` alone (`--x`), since the kernel loads it.
- **Execute permission is checked on top of the mount options:** a filesystem mounted `noexec` won't run anything, whatever the permission bits say.

### Directories

To reach `/a/b/c/file`, you need `x` on `/`, `/a`, `/a/b` **and** `/a/b/c`, and then whatever permission the operation needs on `file` itself.

What each combination allows on a directory (verified on Linux as a non-root user):

| Mode | What you can do |
|---|---|
| `---` | Nothing |
| `r--` | List the names, but you can't `stat` the entries or open them. `ls -l` shows question marks for every field but the type (`-?????????`, `d?????????`) and an error for each entry. |
| `--x` | Open files whose names you already know, but you can't list the directory. People sometimes use this to "hide" files they share by exact path. |
| `r-x` | Normal read-only directory: list and open |
| `-wx` | Create, delete and rename entries by name, but you can't list them |
| `rw-` | Effectively the same as `r--`, because `w` does nothing without `x` |
| `rwx` | Full control of the directory's entries |

In practice, where `shared/` is mode `777`, the deletion rule lets Bob remove Alice's read-only file, which is exactly what the sticky bit, covered next, exists to prevent:

```console
alice$ echo x > shared/alice.txt && chmod 444 shared/alice.txt
bob$ rm -f shared/alice.txt     # succeeds: bob can write to the directory
```

---

## 6. The special bits: setuid, setgid, sticky

### Set-user-ID (`4000`, `u+s`)

**On an executable file**, the program runs with the **file owner's** user ID as its effective user ID instead of the caller's, which is how an ordinary user can change their password: `passwd` is owned by root and marked setuid.

```console
$ ls -l /usr/bin/passwd
-rwsr-xr-x 1 root root 64152 May 30  2024 /usr/bin/passwd
```

- **Scripts:** Linux and most modern Unixes ignore setuid on interpreted (`#!`) scripts, because the gap between the kernel checking the file and the interpreter opening it was a long-standing security hole.
- **Automatic clearing:** when a non-root user writes to the file, the kernel clears setuid, and setgid too when group execute is set, so a modified program can't keep elevated privileges, and `chown` clears them by the same rule.
- **Mount option:** on a filesystem mounted `nosuid`, the kernel ignores setuid and setgid.
- **On directories:** Linux ignores it, but FreeBSD can use it, with the `suiddir` mount option on UFS and a kernel built with `SUIDDIR`, to make new files inherit the directory's owner.
- **Security:** setuid-root programs are a classic place for privilege escalation; to audit them, run `find / -xdev -type f -perm -4000`.

### Set-group-ID (`2000`, `g+s`)

**On an executable file**, the program runs with the **file's group** as its effective group ID, as in tools that need to read `/etc/shadow` through the `shadow` group, such as `chage` and `unix_chkpwd` on Debian and Ubuntu.

**On a directory**, it means **group inheritance**: new files and subdirectories inherit the directory's group instead of the creator's primary group, and new subdirectories also inherit the setgid bit, so the behaviour carries down the directory tree, and this is the standard setup for shared project folders:

```console
# chgrp team /srv/proj && chmod 2775 /srv/proj
alice$ touch /srv/proj/new; mkdir /srv/proj/sub
$ stat -c '%A %G %n' /srv/proj/new /srv/proj/sub
-rw-r--r-- team /srv/proj/new
drwxr-sr-x team /srv/proj/sub
```

Group inheritance only applies when an item is created, so files moved into the directory keep their group, and BSD-derived systems apply it to every directory by default.

- If an unprivileged user sets `g+s` on a file whose group they don't belong to, Linux silently drops the bit.
- On older System V systems, setgid *without* group execute meant "mandatory file locking", which Linux removed in kernel 5.15.

### Sticky (`1000`, `+t`)

**On a directory**, it means **restricted deletion**: anyone with write access can still create files, but only the file's owner, the directory's owner, or root can delete or rename a given entry, which is what makes a world-writable `/tmp` safe to share:

```console
$ ls -ld /tmp
drwxrwxrwt 5 root root 4096 Dec 13 11:26 /tmp
```

It doesn't protect file *contents*, though: if Alice's file in a sticky directory is mode `666`, Bob can't delete it, but he can still write to it, except that where `fs.protected_regular` is set (Ubuntu's default is 2), an open that may create the file, such as the shell's `>>`, is refused.

Linux adds hardening in sticky, world-writable directories through the sysctls `fs.protected_symlinks`, `fs.protected_regular` and `fs.protected_fifos`.

**On a file**, it originally told the system to keep a program's text in swap after it exited, so the next run started faster, which is the usual account of the name "sticky", but Linux and the modern BSDs ignore it on files.

---

## 7. Default modes and the umask

When a program creates a file, it asks for a mode, usually `0666` for data files and `0777` for directories or compiler output, and the kernel then **clears** every bit that is set in the process's **umask**:

```
final mode = requested mode AND (NOT umask)
```

| umask | New file (from 666) | New directory (from 777) | Typical use |
|---:|---:|---:|---|
| `022` | `644` `rw-r--r--` | `755` `rwxr-xr-x` | Most distributions' default |
| `002` | `664` `rw-rw-r--` | `775` `rwxrwxr-x` | User-private-group setups, shared team folders |
| `027` | `640` `rw-r-----` | `750` `rwxr-x---` | Hardened servers |
| `077` | `600` `rw-------` | `700` `rwx------` | Private by default |

- The umask **only removes** bits and never adds any, which is why new files aren't executable (the program never asked for `x`), and it works **bitwise, not by subtraction**: with umask `033`, a new file comes out `644`, not `633`, and worked examples are in [Octal notation](octal-notation.md#6-the-umask-in-octal).
- It's a **per-process** setting that child processes inherit, which shells set in profile files and services in their own configuration (for example, systemd's `UMask=`), and a **default ACL** on the parent directory takes its place for files created there.

---

## 8. Who can change mode bits

- Only the **file's owner** or a privileged process (root, or `CAP_FOWNER` on Linux) can change the mode bits (membership in the file's group isn't enough), and `chmod` updates the file's **ctime** (status-change time), not its mtime.
- **Symlinks:** `chmod` follows the link and changes the target, and on Linux a symlink's own mode is meaningless and always shows as `lrwxrwxrwx`, while BSD and macOS have `lchmod`/`chmod -h` for the link itself.
- **Filesystems without Unix modes** (FAT, exFAT, many SMB mounts) don't store mode bits, so the driver makes them up from mount options such as `uid=`, `gid=`, `umask=`, `fmask=` and `dmask=`, and `chmod` either fails or quietly does nothing.

---

## 9. What can override mode bits

Mode bits are the base layer of access control, but other layers can override them:

| Layer | What it does | Tools |
|---|---|---|
| POSIX ACLs | Per-user and per-group entries beyond the three classes | `getfacl`, `setfacl` |
| NFSv4 / macOS / ZFS ACLs | Richer allow/deny ACL models | `nfs4_setfacl`, `chmod +a` (macOS) |
| File attributes | Immutable (`+i`) or append-only (`+a`), which even root's `chmod a+w` can't get past | `chattr`, `lsattr`, `chflags` |
| Mount options | `ro`, `noexec`, `nosuid`, `nodev` | `mount`, `/etc/fstab` |
| Mandatory access control | Policy checked after the mode bits allow access | SELinux, AppArmor, macOS sandbox |
| File capabilities | Grant one specific privilege instead of full setuid-root | `setcap`, `getcap` |

`ls -l` marks some of these with a character after the mode: `+` means the file has an ACL, `.` means it has an SELinux security context (GNU `ls`), and `@` means it has extended attributes (macOS).

---

## 10. Inspecting mode bits

```sh
# Human-readable
ls -l file
ls -ld directory             # the directory itself, not its contents

# Symbolic and octal side by side
stat -c '%A %a %U:%G %n' file        # GNU/Linux  →  -rw-r--r-- 644 alice:alice file
stat -f '%Sp %Lp %Su:%Sg %N' file    # macOS/BSD

# The whole st_mode, including type
stat -c '%f' file                    # hex, GNU
python3 -c 'import os,stat,sys; m=os.stat(sys.argv[1]).st_mode; print(oct(m), stat.filemode(m))' file

# Find files by their bits
find / -xdev -type f -perm -4000     # setuid
find / -xdev -type f -perm -2000     # setgid
find . -type f -perm -o=w            # world-writable files
```

In C:

```c
#include <stdio.h>
#include <sys/stat.h>

int main(int argc, char **argv) {
    struct stat st;
    if (argc < 2 || stat(argv[1], &st) != 0) return 1;
    if (S_ISDIR(st.st_mode))      puts("directory");
    if (st.st_mode & S_IWOTH)     puts("world-writable!");
    if (st.st_mode & S_ISUID)     puts("setuid");
    printf("permissions: %04o\n", (unsigned)(st.st_mode & 07777));
    return 0;
}
```

---

## 11. Quick reference

```
                special   user    group   other
bit value       4 2 1     4 2 1   4 2 1   4 2 1
meaning         s s t     r w x   r w x   r w x
                │ │ └ sticky: restricted delete (dirs)
                │ └── setgid: run as file's group / inherit group (dirs)
                └──── setuid: run as file's owner
```

- Class selection: **owner → group → other**, first match only.
- Directory `x` = traverse, `r` = list, `w` + `x` = create/delete/rename, and deleting a file depends on the **directory's** mode (and its sticky bit), not the file's.
- New-file mode = requested mode with the umask bits **cleared**.

**See also:** [Symbolic notation](symbolic-notation.md) · [Octal notation](octal-notation.md) · [History](index.md#a-short-history-of-unix-mode-bits)
