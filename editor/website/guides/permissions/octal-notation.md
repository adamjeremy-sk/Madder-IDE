# Octal Notation

> **Unix permissions guide** · [Index & history](index.md) · [Mode bits](mode-bits.md) · [Symbolic notation](symbolic-notation.md) · **Octal notation**

Octal notation writes a file's permission bits as a base-8 number, such as `644`, `755` or `2775`, and is compact, exact and **absolute**: it states the whole mode rather than describing a change. This page covers how to read and write it, how to convert to and from symbolic notation, the umask, and the traps that come with octal in shells, programming languages and configuration files.

> All command output shown was produced on Linux with GNU coreutils 9.4, and all arithmetic was checked in Python.

## Contents

1. [Why octal?](#1-why-octal)
2. [Digit values](#2-digit-values)
3. [Reading a three-digit mode](#3-reading-a-three-digit-mode)
4. [The fourth digit: special bits](#4-the-fourth-digit-special-bits)
5. [Converting between octal and symbolic](#5-converting-between-octal-and-symbolic)
6. [The umask in octal](#6-the-umask-in-octal)
7. [The GNU directory caveat](#7-the-gnu-directory-caveat)
8. [Full st_mode values: six digits](#8-full-st_mode-values-six-digits)
9. [Octal in programming languages and config files](#9-octal-in-programming-languages-and-config-files)
10. [Bit arithmetic with octal](#10-bit-arithmetic-with-octal)
11. [find -perm with octal](#11-find--perm-with-octal)
12. [Common modes reference](#12-common-modes-reference)

---

## 1. Why octal?

Since each octal digit represents exactly **three bits** (8 = 2³) and Unix permissions come in groups of three (`rwx` for user, group and other), every digit corresponds to one permission class:

```
 symbolic    r w x   r - x   r - x
 binary      1 1 1   1 0 1   1 0 1
 octal         7       5       5      →  755
```

Hexadecimal (4 bits per digit) would split the groups awkwardly and decimal doesn't line up with bits at all; octal was also the natural choice on the DEC PDP machines where Unix was born, and the very first Unix `chmod` in 1971 already took an octal argument (see [History](index.md#a-short-history-of-unix-mode-bits)).

---

## 2. Digit values

Within each triplet, **r = 4, w = 2, x = 1**, and the triplet's octal digit is the sum of the values of the permissions it grants:

| Octal | Binary | Symbolic | Meaning |
|:---:|:---:|:---:|---|
| 0 | `000` | `---` | no access |
| 1 | `001` | `--x` | execute only |
| 2 | `010` | `-w-` | write only |
| 3 | `011` | `-wx` | write + execute |
| 4 | `100` | `r--` | read only |
| 5 | `101` | `r-x` | read + execute |
| 6 | `110` | `rw-` | read + write |
| 7 | `111` | `rwx` | everything |

Since each value is a different power of two, every sum is unique (6 can only be 4+2, and 5 can only be 4+1), and only the digits 0–7 are valid, so `chmod 8 f` gives `invalid mode`.

---

## 3. Reading a three-digit mode

```
  7   5   0
  │   │   └─ other:  0 = ---
  │   └───── group:  5 = r-x
  └───────── user:   7 = rwx
→ rwxr-x---
```

**Numeric modes are absolute:** `chmod 640 f` sets the mode to exactly `rw-r-----`, whatever it was before, so to *edit* a mode (add one bit, keep the rest), use [symbolic notation](symbolic-notation.md).

**Short numeric modes are padded on the left with zeros**, not on the right:

```console
$ chmod 7 f;  stat -c '%A %a' f
-------rwx 7          # 7 means 007, not 700
$ chmod 44 f; stat -c '%A %a' f
----r--r-- 44         # 44 means 044
```

---

## 4. The fourth digit: special bits

A leading fourth digit holds the special bits (setuid, setgid and sticky), using the same 4/2/1 weights as the permission digits:

| Value | Bit | Symbolic |
|:---:|---|---|
| 4 | setuid | `u+s` → `s`/`S` in the user execute slot |
| 2 | setgid | `g+s` → `s`/`S` in the group execute slot |
| 1 | sticky | `+t` → `t`/`T` in the other execute slot |

| Leading digit | Bits | Example | Result |
|:---:|---|---|---|
| 0 | none | `0755` | `rwxr-xr-x` |
| 1 | sticky | `1777` | `rwxrwxrwt` (`/tmp`) |
| 2 | setgid | `2775` | `rwxrwsr-x` (shared folder) |
| 3 | setgid + sticky | `3770` | `rwxrws--T` |
| 4 | setuid | `4755` | `rwsr-xr-x` (`passwd`) |
| 5 | setuid + sticky | `5755` | `rwsr-xr-t` |
| 6 | setuid + setgid | `6755` | `rwsr-sr-x` |
| 7 | all three | `7755` | `rwsr-sr-t` |

A three-digit mode is really a four-digit mode with a leading `0` (`chmod 755` means `chmod 0755`), so on a regular file, though not on a directory (see §7), it **clears** any special bits:

```console
$ chmod 4755 f; chmod 0644 f; stat -c '%A %a' f
-rw-r--r-- 644
```

---

## 5. Converting between octal and symbolic

### Symbolic → octal

1. Drop the file-type character, split the remaining nine characters into three triplets, and in each triplet add 4 for `r`, 2 for `w` and 1 for `x`, counting a lowercase `s` or `t` as `x`.
2. Build the special digit from the execute slots: `s`/`S` in the user execute slot adds 4, `s`/`S` in the group execute slot adds 2, and `t`/`T` in the other execute slot adds 1.

| Permission string | Triplets | Special | Octal |
|---|---|:---:|:---:|
| `-rw-r--r--` | 6 4 4 | 0 | `0644` |
| `-rwsr-x---` | 7 5 0 (`s` counts as x) | 4 | `4750` |
| `drwxrwsr-x` | 7 7 5 | 2 | `2775` |
| `-rwSr--r--` | 6 4 4 (`S` = no x) | 4 | `4644` |
| `drwxrwxrwT` | 7 7 6 (`T` = no x) | 1 | `1776` |
| `-rwxrws--T` | 7 7 0 | 2+1 = 3 | `3770` |

### Octal → symbolic

Turn each of the last three digits into its symbolic `rwx` triplet using the table in §2, then, if there's a fourth digit, mark the corresponding execute slot: lowercase (`s`/`t`) if `x` is already there, uppercase (`S`/`T`) if it isn't.

In the example `6750`, the last three digits `7 5 0` give `rwx r-x ---`, and the leading 6 (4 + 2) marks setuid and setgid in the user and group execute slots, which turns that into `rws r-s ---`, or **`rwsr-s---`**.

### Using tools

```sh
stat -c '%a %A' file                                   # GNU: octal + symbolic
stat -f '%Lp %Sp' file                                 # macOS/BSD
python3 -c 'import stat; print(stat.filemode(0o100000 | 0o2775))'   # -rwxrwsr-x
```

---

## 6. The umask in octal

The umask lists the permission bits to **block** on new files, and the kernel computes each new file's mode from the requested mode and the umask:

```
new mode = requested & ~umask
```

The usual requested modes are `666` for regular files and `777` for directories, from which each umask digit leaves the following permissions:

| umask digit | Blocks | File (from 6) | Directory (from 7) |
|:---:|---|:---:|:---:|
| 0 | nothing | 6 `rw-` | 7 `rwx` |
| 1 | x | 6 `rw-` | 6 `rw-` |
| 2 | w | 4 `r--` | 5 `r-x` |
| 3 | w, x | 4 `r--` | 4 `r--` |
| 4 | r | 2 `-w-` | 3 `-wx` |
| 5 | r, x | 2 `-w-` | 2 `-w-` |
| 6 | r, w | 0 `---` | 1 `--x` |
| 7 | everything | 0 `---` | 0 `---` |

### It's AND-NOT, not subtraction

Subtracting the umask from the requested mode gives the right answer for the common umasks `022` and `002`, which is why the myth persists, but it breaks as soon as the umask blocks a bit that the requested mode didn't include:

```
666 - 033 = 633   ← wrong: claims group and other have w+x
666 & ~033:
   110 110 110   (666)
 & 111 100 100   (~033)
 = 110 100 100   = 644   ← correct
```

```console
$ (umask 033; touch u33; stat -c '%A %a' u33)
-rw-r--r-- 644
```

### Common values

| umask | Files | Directories |
|:---:|:---:|:---:|
| `022` | 644 | 755 |
| `002` | 664 | 775 |
| `007` | 660 | 770 |
| `027` | 640 | 750 |
| `077` | 600 | 700 |

`umask` with no argument prints the octal value (`0022`), whereas `umask -S` prints the symbolic form, which lists what's **allowed** (`u=rwx,g=rx,o=rx`), the opposite way round.

---

## 7. The GNU directory caveat

GNU `chmod` **keeps the setuid and setgid bits on directories** when you give a normal numeric mode, so that an ordinary `chmod 755` doesn't accidentally break group inheritance:

```console
$ chmod 2775 sg; chmod 755 sg;  stat -c '%A %a' sg
drwxr-sr-x 2755       # setgid survived
$ chmod 2775 sg; chmod 0755 sg; stat -c '%A %a' sg
drwxr-sr-x 2755       # a single leading zero doesn't help
```

To really clear these bits on a directory, use a numeric mode with **five digits** (`00755`), a leading `=` or a leading `-`, or just use symbolic `g-s`:

```console
$ chmod 2775 sg; chmod 00755 sg; stat -c '%A %a' sg
drwxr-xr-x 755
$ chmod 2775 sg; chmod =755 sg;  stat -c '%A %a' sg
drwxr-xr-x 755
$ chmod 2775 sg; chmod -6000 sg; stat -c '%A %a' sg
drwxrwxr-x 775        # -6000 removes only those bits; the rest is untouched
```

This is GNU behaviour, whereas BSD and macOS `chmod 755` sets exactly `0755`, and regular files are unaffected: `chmod 755` on a setgid file clears it.

---

## 8. Full st_mode values: six digits

Below the permission digits, the full `st_mode` also stores the file type, and written in octal it's usually six digits:

| Full mode | Type part | Permission part | Means |
|---|---|---|---|
| `0100644` | `0100000` regular | `0644` | normal file |
| `0100755` | `0100000` regular | `0755` | executable file |
| `0040755` | `0040000` directory | `0755` | normal directory |
| `0041777` | `0040000` directory | `1777` | sticky dir like `/tmp` |
| `0120777` | `0120000` symlink | `0777` | symlink |

You'll see such full modes, in octal or in hexadecimal, in the following places:

- **Python:** `oct(os.stat(p).st_mode)` returns the full mode, file type included, as `'0o100755'`, so to get just the permission bits, use `stat.S_IMODE(m)` or `m & 0o7777`.
- **Git:** tree entries and diffs show `100644`, `100755`, `120000` (symlink), `040000` (tree) and `160000` (submodule), and `old mode 100644` / `new mode 100755` in a diff means the executable bit was flipped.
- **tar/cpio headers** store modes as octal ASCII text, whereas **GNU `stat -c %f`** prints the raw mode in **hexadecimal** (`81ed` = `0100755`) and `%a` prints the octal permission bits.

---

## 9. Octal in programming languages and config files

The same number in the wrong base gives the wrong permissions: decimal `755` is octal `1363`, which is `--wxrw--wt`.

| Language / format | Octal 755 written as | Notes |
|---|---|---|
| C, C++ | `0755` | A leading zero means octal |
| Python 3 | `0o755` | `0755` is a **SyntaxError**. `os.chmod(p, 755)` silently sets `--wxrw--wt`. |
| JavaScript / Node | `0o755` | Legacy `0755` is banned in strict mode. Node's `fs.chmod` also accepts the string `'755'`. |
| Go | `0o755` or `0755` | `0o` form since Go 1.13 |
| Rust | `0o755` | |
| Ruby | `0o755` or `0755` | |
| Perl | `0755` | `chmod 755, $f` is decimal, a classic bug. Use `oct("755")` to parse strings. |
| PHP | `0755` (`0o755` since 8.1) | |
| Java | `0755` | Or `PosixFilePermissions.fromString("rwxr-xr-x")` |
| Bash arithmetic | `$((0755))` or `$((8#755))` | Both give 493 |
| JSON | `493` | No octal in JSON, so write the decimal value |
| YAML 1.1 / Ansible | `'0755'` (quoted) | Unquoted `0755` is octal in YAML 1.1, but unquoted `755` is decimal. Ansible recommends quoting the value so it can do the octal conversion itself. Symbolic `u=rwx,go=rx` avoids the problem. |
| YAML 1.2 | `0o755` | |

These decimal equivalents are useful when a JSON API or a log shows a mode as a plain integer:

| Octal | Decimal | | Octal | Decimal |
|:---:|:---:|---|:---:|:---:|
| 0400 | 256 | | 0700 | 448 |
| 0444 | 292 | | 0750 | 488 |
| 0600 | 384 | | 0755 | 493 |
| 0640 | 416 | | 0775 | 509 |
| 0644 | 420 | | 0777 | 511 |
| 0664 | 436 | | 1777 | 1023 |

In the shell, `printf` converts in both directions, `%d` from octal to decimal and `%o` from decimal to octal:

```console
$ printf '%d\n' 0755       # octal → decimal
493
$ printf '%o\n' 493        # decimal → octal
755
```

---

## 10. Bit arithmetic with octal

Since each bit has a fixed octal value, you can edit modes with bitwise operators, which is what `chmod`'s symbolic engine does internally:

| Operation | Expression | Example |
|---|---|---|
| Add bits | `mode \| bits` | `0644 \| 0111` = `0755` (add x for all) |
| Remove bits | `mode & ~bits` | `04755 & ~06000` = `0755` (drop setuid/setgid) |
| Test a bit | `mode & bit` | `mode & 0002` non-zero → world-writable |
| Toggle bits | `mode ^ bits` | `0644 ^ 0100` = `0744` |
| Permission part only | `mode & 07777` | strips the file type |

```console
$ printf '%o\n' $(( 0644 | 0111 ))
755
$ printf '%04o\n' $(( 04755 & ~06000 ))
0755
```

```python
import os, stat
m = os.stat("file").st_mode
os.chmod("file", stat.S_IMODE(m) | stat.S_IXUSR)    # like chmod u+x
if m & stat.S_IWOTH:
    print("world-writable")
```

---

## 11. find -perm with octal

| Form | Matches when | Example |
|---|---|---|
| `-perm 644` | the mode is **exactly** 0644 | find files that are exactly `rw-r--r--` |
| `-perm -644` | **all** of these bits are set (others may be too) | `-perm -4000` finds setuid files |
| `-perm /022` | **any** of these bits is set (GNU) | `-perm /022` finds group- or world-writable files |

```sh
find / -xdev -type f -perm -4000          # setuid
find / -xdev -type f -perm -2000          # setgid
find . -type f -perm /002                 # world-writable files
find ~/.ssh -type f ! -perm 600           # keys that aren't exactly 600
```

Older documentation uses `-perm +022` for "any", but current GNU find rejects it as an invalid mode, so use `/022` instead.

---

## 12. Common modes reference

### Files

| Octal | Symbolic | Typical use |
|:---:|---|---|
| `400` | `-r--------` | Read-only secret (e.g. AWS `.pem` keys) |
| `440` | `-r--r-----` | Read-only, shared with group (e.g. `/etc/sudoers`) |
| `444` | `-r--r--r--` | Read-only for everyone |
| `600` | `-rw-------` | Private files: SSH private keys, `~/.netrc`, `.env` |
| `640` | `-rw-r-----` | Config readable by a service group (e.g. `/etc/shadow` on Debian/Ubuntu, group `shadow`) |
| `644` | `-rw-r--r--` | Normal file: documents, web content, most configs |
| `660` | `-rw-rw----` | Shared with group, hidden from others |
| `664` | `-rw-rw-r--` | Group-editable, world-readable |
| `700` | `-rwx------` | Private script |
| `750` | `-rwxr-x---` | Script runnable by group |
| `755` | `-rwxr-xr-x` | Normal program or script |
| `4755` | `-rwsr-xr-x` | setuid program (`passwd`, `sudo`) |
| `2755` | `-rwxr-sr-x` | setgid program |
| `666` | `-rw-rw-rw-` | World-writable: avoid (except device nodes such as `/dev/null`) |
| `777` | `-rwxrwxrwx` | World-writable and executable: almost always wrong |

### Directories

| Octal | Symbolic | Typical use |
|:---:|---|---|
| `700` | `drwx------` | Private: `~/.ssh`, `~/.gnupg` |
| `711` | `drwx--x--x` | Others can traverse but not list (some home-directory setups) |
| `750` | `drwxr-x---` | Group can enter and list |
| `755` | `drwxr-xr-x` | Normal directory |
| `770` | `drwxrwx---` | Team directory, no outsiders |
| `775` | `drwxrwxr-x` | Team-writable, world-readable |
| `2770` | `drwxrws---` | Team directory with group inheritance |
| `2775` | `drwxrwsr-x` | Shared project directory with group inheritance |
| `1777` | `drwxrwxrwt` | `/tmp`, `/var/tmp`: world-writable with restricted deletion |
| `1770` | `drwxrwx--T` | Group drop folder where members can't delete each other's files |

### Mental shortcuts

- **6 = read/write, 4 = read, 7 = everything, 5 = read/run, 0 = nothing**, so `x44` patterns (`644`, `744`) mean "everyone can read" and `x00` patterns (`600`, `700`) mean "owner only".
- If a file needs `7` but isn't a program or script, something's off and `6` is the digit to use, whereas directories almost always need `x` wherever they have `r`: `5` or `7`, rarely `4` or `6`.

**See also:** [Mode bits](mode-bits.md) · [Symbolic notation](symbolic-notation.md) · [History](index.md#a-short-history-of-unix-mode-bits)
