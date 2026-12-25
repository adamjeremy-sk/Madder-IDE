# Symbolic Notation

> **Unix permissions guide** · [Index & history](index.md) · [Mode bits](mode-bits.md) · **Symbolic notation** · [Octal notation](octal-notation.md)

"Symbolic notation" covers two related things: **the permission string** that `ls -l` and `stat` print, such as `-rwxr-sr-x`, which is how you *read* a mode, and **symbolic mode expressions** such as `u+x,go-w`, which `chmod` (and `umask`, `find`, `mkdir -m`, `install -m`…) accept, and which are how you *change* a mode by describing an edit instead of giving the whole number. This page covers both, while the underlying bits themselves are explained in [Mode bits](mode-bits.md).

> Every example below was run on Linux with GNU coreutils 9.4 under `umask 022`, and the output shown is the real output.

## Contents

1. [Reading the permission string](#1-reading-the-permission-string)
2. [Special-bit letters: s, S, t, T](#2-special-bit-letters-s-s-t-t)
3. [The chmod symbolic grammar](#3-the-chmod-symbolic-grammar)
4. [Add, remove, set: the three operators](#4-add-remove-set-the-three-operators)
5. [Leaving out "who": the umask trap](#5-leaving-out-who-the-umask-trap)
6. [Capital X: conditional execute](#6-capital-x-conditional-execute)
7. [Setting special bits symbolically](#7-setting-special-bits-symbolically)
8. [Copying permissions between classes](#8-copying-permissions-between-classes)
9. [Multiple clauses and evaluation order](#9-multiple-clauses-and-evaluation-order)
10. [Recipes](#10-recipes)
11. [Symbolic notation outside chmod](#11-symbolic-notation-outside-chmod)
12. [Platform differences](#12-platform-differences)
13. [Common mistakes](#13-common-mistakes)

---

## 1. Reading the permission string

`ls -l` prints a 10-character string, optionally followed by an 11th marker character, whose first position gives the file type:

```
-rwxr-xr--+
│└┬┘└┬┘└┬┘│
│ │  │  │ └─ 11th char (optional): + ACL, . SELinux context, @ xattrs (macOS)
│ │  │  └─── other:  r-- (positions 8–10)
│ │  └────── group:  r-x (positions 5–7)
│ └───────── user:   rwx (positions 2–4)
└─────────── file type
```

| Char | Type |
|:---:|---|
| `-` | regular file |
| `d` | directory |
| `l` | symbolic link |
| `c` | character device (e.g. `/dev/null`) |
| `b` | block device (e.g. a disk) |
| `p` | FIFO / named pipe |
| `s` | socket |

**Positions 2–10** are three `rwx` triplets, for user (owner), group and other, and each position holds either its letter or `-`:

| Position in triplet | Letter | Meaning when set |
|---|:---:|---|
| 1st | `r` | read (or list, for a directory) |
| 2nd | `w` | write (or create/delete entries, for a directory) |
| 3rd | `x` | execute (or search/traverse, for a directory), and also where special bits show up (next section) |

**Worked examples**

| String | Octal | Plain English |
|---|:---:|---|
| `-rw-r--r--` | 644 | Owner reads and writes; everyone else reads |
| `-rwxr-xr-x` | 755 | Owner has full access; everyone else can read and run it |
| `-rw-------` | 600 | Owner only (SSH private keys, secrets) |
| `-rw-rw-r--` | 664 | Owner and group edit; others read |
| `drwxr-x---` | 750 | Directory: owner full, group can list and enter, others locked out |
| `drwx--x--x` | 711 | Directory others can pass through but not list |
| `-r--------` | 400 | Owner read-only |
| `----------` | 000 | No access (root can still read it) |
| `lrwxrwxrwx` | 777 | Symlink. On Linux this mode is always shown and doesn't mean anything. |

---

## 2. Special-bit letters: s, S, t, T

Having no positions of their own, the three special bits each **share the execute slot** of one triplet, and the case of the letter tells you whether the underlying `x` is also set:

| Bit | Shown in | Lowercase = bit **and** `x` set | Uppercase = bit set, `x` **not** set |
|---|---|:---:|:---:|
| setuid | user `x` slot (position 4) | `s` | `S` |
| setgid | group `x` slot (position 7) | `s` | `S` |
| sticky | other `x` slot (position 10) | `t` | `T` |

```console
$ chmod 755 f; chmod u+s,g+s,+t f; stat -c '%A %a' f
-rwsr-sr-t 7755
$ chmod 644 f; chmod u+s,g+s,o+t f; stat -c '%A %a' f
-rwSr-Sr-T 7644
```

**An uppercase `S` on a regular file usually means a mistake,** because setuid or setgid on something nobody can execute has no effect, whereas an uppercase `T` on a directory is fine, since the sticky bit still restricts deletion even when others can't search the directory.

**Real-world examples**

| String | Octal | What it is |
|---|:---:|---|
| `-rwsr-xr-x` | 4755 | setuid-root program such as `/usr/bin/passwd` |
| `-rwxr-sr-x` | 2755 | setgid program, e.g. `chage` (group `shadow`) |
| `drwxrwsr-x` | 2775 | Shared project directory: new files inherit its group |
| `drwxrwxrwt` | 1777 | `/tmp`: world-writable with restricted deletion |

---

## 3. The chmod symbolic grammar

A symbolic mode is one or more **clauses** separated by commas, with no spaces, as this grammar, simplified from the POSIX `chmod` grammar, shows:

```
mode    ::= clause [ , clause ]...
clause  ::= [who...] action [action]...
action  ::= op [perm...]   |   op permcopy
who     ::= u | g | o | a
op      ::= + | - | =
perm    ::= r | w | x | X | s | t
permcopy::= u | g | o
```

**Who: the classes whose bits change**

| Symbol | Class |
|:---:|---|
| `u` | user: the file's owner |
| `g` | group: the file's group |
| `o` | others: everyone else |
| `a` | all: the same as `ugo` |
| *(omitted)* | like `a`, **but bits set in the umask are left alone** (see §5) |

> `o` means **others**, not owner, and mixing these up is one of the most common chmod mistakes.

**Op: what to do with those bits**

| Symbol | Effect |
|:---:|---|
| `+` | turn the listed bits **on** and leave the rest unchanged |
| `-` | turn the listed bits **off** and leave the rest unchanged |
| `=` | set the class to **exactly** the listed bits and clear everything else in that class (on a directory, GNU chmod keeps setuid and setgid unless the clause names `s`) |

**Perm: the bits**

| Symbol | Bit |
|:---:|---|
| `r` | read |
| `w` | write |
| `x` | execute / search |
| `X` | execute/search **only if** the target is a directory or already has some execute bit (§6) |
| `s` | setuid (with `u`) or setgid (with `g`) |
| `t` | sticky |
| `u` / `g` / `o` | copy that class's *current* bits (§8) |

---

## 4. Add, remove, set: the three operators

`+` and `-` are **relative**, since they edit the current mode, whereas `=` is **absolute within its class**, except that on a directory GNU chmod's `=` keeps the setuid and setgid bits unless the clause names `s`, as its numeric modes do ([the GNU directory caveat](octal-notation.md#7-the-gnu-directory-caveat)). One clause can also hold several actions for the same class, and symbolic modes are the easiest way to clear the special bits, as the last two examples show:

```console
$ chmod 640 f; chmod ug=rw,o=r f; stat -c '%A %a' f
-rw-rw-r-- 664
$ chmod 777 f; chmod go= f; stat -c '%A %a' f          # = with nothing clears the class
-rwx------ 700
$ chmod 755 f; chmod = f; stat -c '%A %a' f            # bare = clears everything
---------- 0
$ chmod 755 f; chmod g-x+w f; stat -c '%A %a' f
-rwxrw-r-x 765
$ chmod 6755 f; chmod a-s f; stat -c '%A %a' f
-rwxr-xr-x 755
```

---

## 5. Leaving out "who": the umask trap

If you write `+w` or `-w` with no `u`/`g`/`o`/`a`, chmod treats it like `a` but **skips any bit that is set in your umask**, a rule that goes back to Seventh Edition Unix and is still required by POSIX. With the common umask `022`, the group and other write bits are masked, so:

```console
$ umask
0022
$ chmod 444 f; chmod +w f; stat -c '%A %a' f      # only the owner gets w
-rw-r--r-- 644
$ chmod 444 f; chmod a+w f; stat -c '%A %a' f     # explicit 'a' ignores the umask
-rw-rw-rw- 666
```

It also works in reverse, so `-w` without a class **doesn't remove** write from group and other, which is more surprising, and GNU chmod warns you about it:

```console
$ chmod 666 f; chmod -w f
chmod: f: new permissions are r--rw-rw-, not r--r--r--
$ stat -c '%A %a' f
-r--rw-rw- 466
```

**Rule of thumb:** use `+x` without a class if you like, since execute is rarely masked, but always write the class (`a-w`, `go-w`) for read and write changes.

---

## 6. Capital X: conditional execute

`X` adds execute/search **only** to directories and to files that already have at least one execute bit set, because it was made for recursive changes, where you want directories to stay enterable but don't want every data file to become executable:

```console
$ chmod 644 f; chmod 700 d; chmod a+X f d; stat -c '%A %a %n' f d
-rw-r--r-- 644 f        # plain file: unchanged
drwx--x--x 711 d        # directory: x added
$ chmod 744 f; chmod go+X f; stat -c '%A %a' f
-rwxr-xr-x 755          # file was already executable by its owner, so x spreads
```

The recursive idiom for "fix a tree so everyone can read it" uses `X`, whereas `chmod -R 755 tree` would wrongly mark every text file as executable, because octal can't express "only if it's a directory":

```console
$ chmod -R u=rwX,go=rX tree
$ stat -c '%A %a %n' tree tree/sub tree/a.txt tree/sub/b.txt tree/run
drwxr-xr-x 755 tree
drwxr-xr-x 755 tree/sub
-rw-r--r-- 644 tree/a.txt
-rw-r--r-- 644 tree/sub/b.txt
-rwxr-xr-x 755 tree/run
```

---

## 7. Setting special bits symbolically

| Goal | Symbolic | Octal equivalent |
|---|---|---|
| Set setuid | `u+s` | add 4000 |
| Set setgid | `g+s` | add 2000 |
| Set both | `ug+s` or `+s` | add 6000 |
| Set sticky | `+t` or `o+t` (`a+t` also works) | add 1000 |
| Clear all three | `a-st` or `ugo-st` | `chmod 0xxx` (but see the [GNU directory caveat](octal-notation.md#7-the-gnu-directory-caveat)) |

`s` only means something for `u` and `g`, so `o+s` is accepted and does nothing, and removing execute keeps the special bit, which then shows in upper case, as the two examples show, while the umask never blocks `s` or `t`, because it covers only the nine `rwx` bits:

```console
$ chmod 755 f; chmod o+s f; stat -c '%A %a' f
-rwxr-xr-x 755
$ chmod 4755 f; chmod u-x f; stat -c '%A %a' f
-rwSr-xr-x 4655
```

---

## 8. Copying permissions between classes

After an operator, `u`, `g` or `o` means "the bits that class has **right now**", and `g=u-w` below is a single clause with two actions, first `=u` and then `-w`:

```console
$ chmod 754 f; chmod o=g f; stat -c '%A %a' f          # others get the group's bits
-rwxr-xr-x 755
$ chmod 700 f; chmod g=u-w f; stat -c '%A %a' f        # group = owner's bits, minus write
-rwxr-x--- 750
$ chmod 644 f; chmod u+x,g=u f; stat -c '%A %a' f      # copy sees the earlier clause's result
-rwxrwxr-- 774
```

---

## 9. Multiple clauses and evaluation order

Clauses run **left to right**, each one seeing the result of the one before, so later clauses win:

```console
$ chmod 000 f; chmod u=rwx,u-x f; stat -c '%A %a' f
-rw------- 600
$ chmod a=rw,u+x f; stat -c '%A %a' f
-rwxrw-rw- 766
$ chmod 755 f; chmod a-x,u+x f; stat -c '%A %a' f      # "executable by the owner only"
-rwxr--r-- 744
```

Don't put spaces in the mode, because `chmod u+x, g+w f` is read as the mode `u+x,` plus two file names.

---

## 10. Recipes

| I want to… | Symbolic | Note |
|---|---|---|
| Make a script runnable | `chmod +x script.sh` or `u+x` | `+x` follows the umask |
| Make it runnable by the owner only | `chmod u+x,go-x file` | |
| Remove write for everyone but the owner | `chmod go-w file` | |
| Make a file private | `chmod go= file` or `u=rw,go= file` | `go=` clears group and other |
| Lock an SSH key | `chmod u=rw,go= ~/.ssh/id_ed25519` | equals `600` |
| Make a directory private | `chmod u=rwx,go= dir` | equals `700`, or `2700` on a setgid directory unless you add `g-s` |
| Share a project folder with a group | `chmod g+rwXs,o= dir` | `s` gives group inheritance |
| Make a tree readable by everyone | `chmod -R u=rwX,go=rX dir` | Directories 755, files 644 (or 755 if already executable) |
| Make a tree group-writable | `chmod -R g+rwX dir` | |
| Create a shared drop folder like /tmp | `chmod a=rwx,+t dir` | equals `1777`, or `3777` on a setgid directory unless you add `g-s` |
| Remove setuid/setgid | `chmod ug-s file` | |
| Give group the owner's rights | `chmod g=u file` | |
| Match another file's mode (GNU) | `chmod --reference=ref file` | |

---

## 11. Symbolic notation outside chmod

**`umask -S`** and symbolic `umask` need care, because in symbolic form you list the bits to **allow**, the opposite of the octal umask, which lists bits to **block**:

```console
$ umask 027; umask -S
u=rwx,g=rx,o=
$ umask u=rwx,g=rx,o=; umask
0027
```

**`find -perm`** also accepts symbolic modes:

```sh
find . -perm -u=x        # owner-executable (all listed bits must be set)
find . -perm /o=w        # writable by others (any listed bit set)
find . -perm -g=w,o=w    # writable by both group and others
find . -perm u=rw,go=r   # exactly 644
```

**Create with a mode right away**, using `mkdir -m` or `install -m`, with no window where the file has the wrong permissions:

```console
$ mkdir -m u=rwx,g=rx,o= d2; stat -c '%A %a' d2
drwxr-x--- 750
$ install -m u=rwx,go=rx /bin/true inst; stat -c '%A %a' inst
-rwxr-xr-x 755
```

**Config tools:** Ansible's `mode:` takes symbolic strings like `u=rw,g=r,o=r`, which sidesteps the octal-quoting trap described in [Octal notation](octal-notation.md#9-octal-in-programming-languages-and-config-files).

---

## 12. Platform differences

| Feature | GNU coreutils (Linux) | BSD / macOS | POSIX |
|---|:---:|:---:|:---:|
| `ugoa`, `+-=`, `rwxXst`, copy `ugo` | ✓ | ✓ | ✓ |
| `-R` recursive | ✓ | ✓ | ✓ |
| `-v` verbose / `-c` report changes only | ✓ / ✓ | ✓ / — | — |
| `--reference=FILE` | ✓ | — | — |
| `-h` change the symlink itself | 9.5 and later | ✓ | — |
| Warning when the umask keeps a no-class `-` clause from removing bits | ✓ | varies | — |
| ACL editing via chmod (`+a`, `-a`, `=a`) | — | macOS | — |

BusyBox `chmod` supports the core POSIX grammar.

---

## 13. Common mistakes

- **Writing the mode carelessly:** `o` is *others* while the owner is `u` (user), a space in the mode breaks it (`u+x, g+w` must be `u+x,g+w`), and a class left out of `w` lets the umask filter `chmod +w` and `chmod -w` (§5), so write `a+w` or `go-w`.
- **`chmod -R 777` or `-R 755` on a tree:** it makes every data file executable and, with 777, world-writable, so use `u=rwX,go=rX` instead.
- **Expecting `-w` to stop deletion:** deletion depends on the *directory's* `w`, `x` and sticky bit, not the file's own bits ([details](mode-bits.md#5-what-r-w-and-x-mean-on-files-and-on-directories)).
- **Trusting an uppercase `S` or mixing up the two forms of `umask`:** after `u+s` an uppercase `S` means the file isn't executable, so setuid does nothing until you add `u+x`, and `umask -S` lists what's *allowed* while the octal value lists what's *blocked*.

**See also:** [Mode bits](mode-bits.md) · [Octal notation](octal-notation.md) · [History](index.md#a-short-history-of-unix-mode-bits)
