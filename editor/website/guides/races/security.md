# Race Conditions: Security Races

> **Race conditions guide** · [Index](index.md) · [Concurrency in code](concurrency-in-code.md) · **Security** · [Databases and distributed systems](databases-and-distributed-systems.md) · [History and incidents](history-and-incidents.md)

This page explains why races are security bugs and how attackers win them: time-of-check-to-time-of-use (TOCTOU) races in all their forms, double fetches, signal-handler and kernel races, "limit overrun" attacks on web applications, ordering races in smart contracts, the techniques that make a tiny window reliable, and the defenses that remove the window altogether. It defines the terms it uses, and its examples are in C and C++, with SQL where the shared state lives in a database.

> *Scope note:* this page is written for developers, reviewers and defenders, and it explains attack techniques at the level needed to recognize and fix vulnerable code, not to build exploits.

---

## Contents

1. [Races in 60 seconds](#1-races-in-60-seconds)
2. [Why races are security bugs](#2-why-races-are-security-bugs)
3. [The TOCTOU family](#3-the-toctou-family)
4. [Double fetches: TOCTOU across a privilege boundary](#4-double-fetches-toctou-across-a-privilege-boundary)
5. [Signal-handler races](#5-signal-handler-races)
6. [Kernel races](#6-kernel-races)
7. [Web and application races](#7-web-and-application-races)
8. [Ordering races in smart contracts](#8-ordering-races-in-smart-contracts)
9. [How attackers win races](#9-how-attackers-win-races)
10. [Defensive principles](#10-defensive-principles)
11. [Case studies](#11-case-studies)
12. [Reviewer's checklist](#12-reviewers-checklist)
13. [Glossary](#13-glossary)
14. [References](#14-references)

---

## 1. Races in 60 seconds

A **race condition** exists when correctness depends on the timing of events that the program doesn't control. In an ordinary bug the timing is random and the failure rare, but in a security bug an attacker *chooses* the timing, by sending requests in parallel, running a thread that flips a value at the right instant, or slowing the victim down, so that a one-in-a-million window becomes a reliable exploit once someone can try a million times or widen the window.

The most common security race is **TOCTOU** (time-of-check-to-time-of-use), in which code checks a condition ("is this user allowed?", "is this file safe?", "is the balance sufficient?", "is this length in bounds?") and then acts on it, assuming that the condition still holds, while the attacker changes the world in between.

---

## 2. Why races are security bugs

Security checks are only as good as the assumption that what was checked is what gets used, and races break that assumption in four broad ways:

| What the attacker changes | Example | Typical impact |
|---|---|---|
| **A name's binding** (which object a path or ID refers to) | swap a file for a symlink between check and open | privileged read, write or delete of arbitrary files |
| **Data after validation** | change a length in shared memory after the kernel checked it | memory corruption, privilege escalation |
| **Program state mid-operation** | interrupt code with a signal whose handler corrupts the heap | remote code execution (regreSSHion) |
| **Business state between steps** | redeem one coupon in 20 parallel requests | money, credits or limits multiplied |

The common thread is a **confused deputy**: a component with authority, such as a setuid program, a kernel, a server or a smart contract, is tricked into exercising that authority on behalf of someone who shouldn't have it, because its view of the world went stale.

---

## 3. The TOCTOU family

The term goes back to a 1974 IBM paper by W. S. McPhee, which described the danger of any gap between a validity check and the operation that depends on it, and the pattern appears wherever state can change between two steps ([History and incidents](history-and-incidents.md#6-security-discovers-the-race-19742005)).

### 3.1 File-system TOCTOU

The textbook case is a setuid-root program that checks a path with the real user's rights and then opens it with its own:

```c
/* VULNERABLE */
if (access(path, W_OK) == 0) {        /* check, as the real user */
    int fd = open(path, O_WRONLY);     /* use, as root: path may now be a symlink to /etc/passwd */
    ...
}
```

Between the `access()` and the `open()`, an attacker replaces `path` with a symbolic link to a file that they can't otherwise write. Variants include predictable names in `/tmp`, recursive deletes or `chown`s that descend into a directory swapped for a link, and path-containment checks ("is it under `/srv/uploads`?") done by resolving a path and then opening it by name.

**Fixes:** operate on file descriptors instead of names (`openat`, `fstat`, `fchown`); make the kernel refuse instead of checking yourself (`O_NOFOLLOW`, `O_CREAT|O_EXCL`, Linux `openat2()` with `RESOLVE_BENEATH` or `RESOLVE_IN_ROOT`); create temporary files with `mkstemp` or `O_TMPFILE`; and perform the operation with the requesting user's privileges, so that the kernel's permission check and the open are one atomic step.

### 3.2 Verify-then-use on content

The same flaw appears whenever a program verifies something by name and then uses it by name, as in a package installer that checks a signature on `/tmp/update.bin` and then installs `/tmp/update.bin`, a loader that hashes a plugin and then `dlopen`s it, or a firmware updater that validates an image in shared storage and then flashes it:

```c
/* VULNERABLE: the file can be replaced between verify and load */
if (verify_signature_file("/var/cache/app/plugin.so"))
    dlopen("/var/cache/app/plugin.so", RTLD_NOW);

/* SAFER: read once into memory you control, verify those bytes, use those bytes */
int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
/* read the whole file into buf, then: */
if (verify_signature_buf(buf, len))
    install_from_buffer(buf, len);       /* or write buf to a private, root-owned location first */
```

**Rule:** what you verify must be the exact bytes you use, so copy them into memory or storage that the attacker can't modify, verify the copy, and use the copy.

### 3.3 Authorization TOCTOU

Applications often check permissions at one point and act at another:

- A job is queued after a check that the user may access a document, and it runs an hour later, after the user's access was revoked.
- A web handler loads a record, checks `record.owner == user` and then updates `WHERE id = ?`, while in the meantime the record was transferred to someone else.
- A user's role is cached in a session object, so a demotion doesn't apply to requests that are already in flight.

**Fixes:** re-check authorization at the point of use; put the authorization condition in the write itself (`UPDATE … WHERE id = ? AND owner_id = ?`, then check the affected-row count); and use short-lived capabilities bound to a specific action.

---

## 4. Double fetches: TOCTOU across a privilege boundary

When a kernel, hypervisor, trusted execution environment or privileged service reads data from memory that a less-privileged party can modify while it's being processed, every read is a separate check, and reading the same value twice is called a **double fetch**:

```c
/* VULNERABLE (kernel-style C, illustrative). A user thread can change uhdr->len
   between fetch #1 and fetch #2. */
struct msg_hdr { u32 len; u8 data[]; };
struct msg_hdr __user *uhdr = (void __user *)arg;
u32 len;

if (get_user(len, &uhdr->len)) return -EFAULT;                 /* fetch #1: read the length */
if (len > MAX_MSG) return -EINVAL;                              /* check it */
if (copy_from_user(kbuf, uhdr, sizeof(struct msg_hdr) + len))   /* fetch #2: copies len AGAIN */
    return -EFAULT;
struct msg_hdr *h = (struct msg_hdr *)kbuf;
process(h->data, h->len);          /* uses the second copy of len, which was never checked */
```

```c
/* FIXED: fetch the header once, validate that copy, and only ever use the validated value */
struct msg_hdr hdr;
if (copy_from_user(&hdr, uhdr, sizeof hdr)) return -EFAULT;     /* single fetch of the header */
if (hdr.len > MAX_MSG) return -EINVAL;
if (copy_from_user(kbuf, uhdr->data, hdr.len)) return -EFAULT;  /* payload only */
process(kbuf, hdr.len);                                         /* validated length */
```

In 2013, Google researchers Mateusz Jurczyk and Gynvael Coldwind built **Bochspwn**, which ran entire operating systems inside an instrumented x86 emulator, Bochs, and flagged kernel code that read the same user address twice; they reported 89 such cases in the Windows kernel and its drivers to Microsoft, which by April 2013 had fixed 36 of them as elevation-of-privilege flaws. Later static analysis of the Linux, FreeBSD and Android kernels found more, mostly in drivers.

The same pattern appears in shared-memory IPC between processes of different privilege, in paravirtualized device rings shared with a hypervisor, and in GPU command buffers, and the rule is always **copy, then validate, then use only the copy**. With compilers, also make sure that the "copy" isn't optimized back into two reads, by using `READ_ONCE` in the kernel or `volatile` or atomic reads for shared memory.

---

## 5. Signal-handler races

A Unix signal handler interrupts the program between arbitrary instructions, so if the handler calls a function that isn't **async-signal-safe** (`malloc`, `free`, `printf`, `syslog`, anything that takes a lock) while the main code was inside that same function, internal state is corrupted. Michal Zalewski's 2001 paper *Delivering Signals for Fun and Profit* showed that this was exploitable and found vulnerable handlers in widely used daemons.

### regreSSHion (CVE-2024-6387)

In July 2024, Qualys disclosed an unauthenticated remote-code-execution bug that gave root on OpenSSH's server on glibc-based Linux:

- If a client doesn't authenticate within `LoginGraceTime` (120 seconds by default), `sshd`'s `SIGALRM` handler runs asynchronously.
- That handler called functions that aren't async-signal-safe, notably `syslog()`, which on glibc can call `malloc()` and `free()`.
- If the alarm fired while the main code was in the middle of `malloc` or `free`, the heap was left inconsistent, and an attacker who shaped the heap carefully could turn that inconsistency into code execution.
- It was a regression of CVE-2006-5051, fixed in 2006, because a 2020 change accidentally removed the `#ifdef DO_LOG_SAFE_IN_SIGHAND` guard in `sigdie()`; the affected versions ran from 8.5p1 to 9.7p1, and 9.8p1 fixed it.
- Exploitation was demonstrated on 32-bit systems and took many attempts over hours, because the attacker has to win a race against a timer, which for an internet-facing service is just a matter of patience.

### Safe signal handling

```c
/* 1. Flag only. */
static volatile sig_atomic_t got_alarm = 0;
static void on_alarm(int sig) { (void)sig; got_alarm = 1; }

/* 2. Self-pipe: wake the main loop, do real work there. */
static int wake_pipe[2];                 /* pipe2(wake_pipe, O_NONBLOCK | O_CLOEXEC) */
static void on_signal(int sig) {
    int saved = errno;
    unsigned char b = (unsigned char)sig;
    (void)write(wake_pipe[1], &b, 1);    /* write() is async-signal-safe */
    errno = saved;
}

/* 3. Linux: signalfd() turns signals into readable fd events, with no handler at all.
   4. Threads: block signals everywhere and handle them in one thread with sigwait(). */
```

**Rules:** a handler may touch only `volatile sig_atomic_t` variables or lock-free atomics, call only functions on POSIX's async-signal-safe list, and must save and restore `errno`, while logging, cleanup and exit paths belong in normal context; a handler that must exit calls `_exit()`, not `exit()`.

---

## 6. Kernel races

Kernels are massively concurrent, with many CPUs, interrupts, preemption and user threads racing on the same objects, and every kernel race is potentially a privilege escalation.

### Dirty COW (CVE-2016-5195)

Dirty COW was a race in the copy-on-write handling of Linux's `mm/gup.c`, present since 2007 and fixed in 4.8.3 in October 2016. Writing to a private, read-only memory mapping should trigger copy-on-write, so that the process gets its own copy and the file is untouched, but by racing a write through `/proc/self/mem` against `madvise(MADV_DONTNEED)`, which discards the private copy, an unprivileged process could get the kernel to write to the original page, and so to read-only, root-owned files. It was exploited in the wild before disclosure and could root Android devices ([History and incidents](history-and-incidents.md#11-modern-security-races-20132025)).

### Use-after-free from refcount and lifetime races

The most common modern kernel exploit primitive is a **use-after-free** caused by a race, in which one path drops the last reference to an object while another path is still using it, or two paths both believe that they are releasing it, after which the attacker reallocates that memory with controlled contents. Kernel defenses include `refcount_t`, whose reference counts saturate instead of wrapping, slab hardening and randomization, and lifetime schemes such as RCU.

### Widening kernel race windows

Attackers widen windows by making the kernel stall at a point of their choosing:

- **userfaultfd** lets a user process handle page faults for its own memory, so if the kernel touches such memory during a system call, the call pauses until the attacker's handler responds, holding the race window open for as long as the attacker wants. Since Linux 5.11, merged at the end of 2020 and released in 2021, setting `vm.unprivileged_userfaultfd` to 0 restricts unprivileged users to faults from user mode, and many distributions set it to 0.
- **FUSE** file systems can be used in a similar way, by pausing on a read.
- CPU pinning, heavy load, and large or slow operations stretch windows further.

### Finding kernel races

**KCSAN**, the Linux kernel's data-race detector, has been in mainline since 5.8 (2020) and runs continuously under the syzkaller/syzbot fuzzer, while Bochspwn-style instrumentation and static double-fetch analyzers target races between user space and the kernel specifically.

---

## 7. Web and application races

Web applications are concurrent by default, since many requests for the same user and the same records are processed in parallel by different threads, processes or servers, yet most business logic is written as if requests were sequential.

### 7.1 Limit overrun

The most common web race is one in which **a limit is checked and then enforced in two separate steps**:

```text
if (coupon.uses < coupon.max_uses):    # check
    apply_discount()                    # act
    coupon.uses += 1                    # update
```

Twenty parallel requests can all pass the check before any of them updates the counter, and the targets include gift cards, vouchers and discount codes, withdrawals and transfers, "one per customer" offers, votes, likes and ratings, invite limits, free-trial credits, rate limits on logins or one-time codes, and inventory.

In 2015, the researcher Egor Homakov showed this on Starbucks' website, where two $5 transfers between gift cards, sent at the same moment from two browser sessions and both drawn from a card that held only $5, both succeeded.

### 7.2 Making remote races precise: the single-packet attack

Remote races used to be unreliable because network jitter spread "simultaneous" requests over many milliseconds, until PortSwigger's James Kettle presented ***Smashing the State Machine: The True Potential of Web Race Conditions*** at Black Hat USA 2023 and introduced the **single-packet attack**. Over HTTP/2, a client sends most of several requests, withholds their final bytes and then releases them all in one TCP packet, so that the server receives them within about a millisecond; Kettle reported a median spread of 1 ms for 20 requests sent from Melbourne to Dublin, against 4 ms for the older **last-byte sync** technique, which does something similar over HTTP/1.1 across multiple connections.

The talk's broader point is that in a race every request is multi-step: code that loads a session, updates one field, writes something and then updates another creates hidden intermediate states, such as a user with a new email address but the old confirmation token, or a session half-switched between accounts, which a parallel request can observe and abuse.

### 7.3 Fixing application races

The fix is almost always to **move the check into the same atomic operation as the write**, usually in the database.

The vulnerable version reads the balance, checks it in application code and writes back a value computed from that read:

```sql
SELECT balance FROM accounts WHERE id = $1;        -- app checks balance >= amount
UPDATE accounts SET balance = $2 WHERE id = $1;    -- writes a value computed from a stale read
```

The fixed version is a single conditional update, whose affected-row count tells the application whether the withdrawal happened:

```sql
UPDATE accounts
   SET balance = balance - $2
 WHERE id = $1 AND balance >= $2;                  -- 1 row = success, 0 rows = insufficient funds
```

```cpp
// C++ with libpq (error handling trimmed)
const char* params[2] = { account_id.c_str(), amount.c_str() };
PGresult* r = PQexecParams(conn,
    "UPDATE accounts SET balance = balance - $2::numeric "
    "WHERE id = $1::bigint AND balance >= $2::numeric",
    2, nullptr, params, nullptr, nullptr, 0);
bool ok = PQresultStatus(r) == PGRES_COMMAND_OK && std::string(PQcmdTuples(r)) == "1";
PQclear(r);
```

Run five times against a balance of 100 in PostgreSQL 16, this code withdrew 30 three times, refused the fourth and fifth withdrawals, and left a balance of 10.

**Single-use tokens and coupons:** let a **unique constraint** do the enforcing:

```sql
-- One redemption per (coupon, user): the second concurrent INSERT fails.
CREATE UNIQUE INDEX one_use ON redemptions (coupon_id, user_id);
INSERT INTO redemptions (coupon_id, user_id) VALUES ($1, $2);

-- A global limit enforced atomically:
UPDATE coupons SET uses = uses + 1
 WHERE id = $1 AND uses < max_uses;                -- check the affected-row count
```

In two concurrent PostgreSQL 16 sessions, the second `INSERT` of the same pair waited for the first transaction to commit and then failed with `duplicate key value violates unique constraint "one_use"`, and with `max_uses` set to 1, two concurrent limit updates left `uses` at 1.

Other tools close the same gap when the check and the write can't be expressed as a single statement:

- **Row locks** (`SELECT … FOR UPDATE`) around a read-check-write sequence inside a transaction.
- **`SERIALIZABLE` isolation**, with the whole transaction retried on every serialization failure.
- **Idempotency keys**, so that a retried or duplicated request has no additional effect.
- **Atomic counters** for rate limits, such as Redis `INCR` followed by a comparison of the returned value, rather than `GET` and then `SET`.
- **Per-user serialization**, with a queue or a lock per account, for complex multi-step flows.
- **No security-relevant state in mutable session objects** that several requests update concurrently.

The [Databases and distributed systems](databases-and-distributed-systems.md#4-isolation-levels-and-their-anomalies) page goes deeper into isolation levels and their anomalies.

### 7.4 Testing your own application

Burp Suite's Repeater can send a group of requests in parallel using the single-packet attack, and Kettle's **Turbo Intruder** extension scripts larger runs. A useful first test for any endpoint that enforces a limit is to send it 20 identical requests at once and see whether more than one succeeds, which you should do only against systems that you're authorized to test.

---

## 8. Ordering races in smart contracts

Blockchains add two twists, since anyone can call a contract's code and the ordering of transactions is partly controlled by others:

- **Reentrancy:** in June 2016, an attacker drained about 3.6 million ether from **The DAO** on Ethereum, because the contract sent funds *before* updating the caller's balance and the recipient's code called back into the withdrawal function while the first call was still in progress, seeing the old balance each time. It's a single-threaded ordering bug with the same shape as check-then-act, and the standard fix is **checks-effects-interactions**, which validates, updates state and *only then* makes external calls, together with reentrancy guards.
- **Transaction-ordering dependence (front-running):** pending transactions are visible in a public mempool and block producers choose their order, so anyone who sees a profitable transaction can submit their own with a higher fee to run first. Contracts must not assume that the state they observed when a transaction was signed is the state when it executes, which is why decentralized exchanges use slippage limits and commit-reveal schemes.

---

## 9. How attackers win races

Defenders often underestimate how reliably races can be won, and knowing the techniques explains why "the window is tiny" is never an argument:

| Technique | Effect |
|---|---|
| **Repetition** | a 0.1% success rate becomes certainty after a few thousand attempts. Services that retry, restart or accept unlimited connections give unlimited attempts. |
| **Parallelism** | many threads, processes or connections hit the window at once. Multi-core machines make true simultaneity the norm. |
| **Synchronization** | single-packet attacks, last-byte sync, inotify (wake the instant a file is touched), barriers in the attacker's own threads |
| **Window widening** | filesystem mazes (deep paths that miss caches), userfaultfd and FUSE stalls, huge inputs, CPU contention, forcing page faults |
| **Atomic swapping** | `renameat2(RENAME_EXCHANGE)` flips a path between two objects, so it's never missing |
| **Pausing the victim** | on Windows, opportunistic locks notify an attacker, and hold the victim's operation, at the instant a file is opened |
| **Making the outcome useful** | heap shaping or spraying so a use-after-free or corrupted heap yields control rather than a crash |

The practical rule for defenders is that **if a race exists, assume that it can be won**, so instead of trying to make the window smaller, remove it.

---

## 10. Defensive principles

1. **Eliminate the gap** by combining check and use into one atomic operation: an atomic instruction, a conditional SQL update, a kernel call with the right flags, or a lock held across both.
2. **Use handles, not names**: resolve a path, ID or reference once into a handle (a file descriptor, a locked row, an object reference) and do all checks and actions through it.
3. **Copy, then validate, then use the copy** whenever data crosses a trust boundary through shared memory or a shared file.
4. **Put authorization in the write**, with `WHERE owner_id = ?` in the same statement and a check of the affected-row count.
5. **Enforce uniqueness and limits in the data layer** (unique constraints, conditional updates, serializable transactions), not in application code that reads first.
6. **Make operations idempotent**, so that duplicates and retries are harmless.
7. **Serialize per principal** when a workflow is too complex to make atomic.
8. **Act with the requester's privileges**, by dropping privileges or impersonating, so that the operating system's own atomic checks protect you.
9. **Keep signal handlers trivial** (a flag, a pipe write, `signalfd`), and never log from them.
10. **Treat every data race in privileged code as a security bug**, because undefined behavior is exploitable.
11. **Test for concurrency explicitly**, with parallel-request tests for every limit, ThreadSanitizer for native code, KCSAN and syzkaller for kernel code, and model checking for protocols.
12. **Guard against regressions** by turning each race fix into a test that tries to reproduce the race, since regreSSHion was a 2006 fix lost in 2020.

---

## 11. Case studies

| Year | Target | Race | Root cause | Lesson |
|---|---|---|---|---|
| 1974 | IBM OS/VS2 | TOCTTOU described | validated parameters could change before use | validated data must be immutable |
| 1990s | Unix setuid programs | `/tmp` and `access()`/`open()` races | check and use by name | use file descriptors and kernel flags |
| 2001 | various daemons | signal-handler races (Zalewski) | non-reentrant calls in handlers | handlers must be trivial |
| 2013 | Windows kernel | 89 double fetches reported (Bochspwn) | user memory read twice | copy once, validate the copy |
| 2015 | Starbucks | gift-card limit overrun | read balance, then write | conditional atomic updates |
| 2016 | Linux kernel | Dirty COW | non-atomic copy-on-write handling | kernel races reach read-only, root-owned files |
| 2016 | The DAO (Ethereum) | reentrancy drain | external call before state update | checks-effects-interactions |
| 2019–25 | Docker, runc | symlink-exchange races | resolve then use paths in hostile file systems | `openat2()`, confined resolution |
| 2023 | web apps generally | single-packet attack | multi-step request handling | remote races are now precise |
| 2024 | OpenSSH | regreSSHion | `syslog()` in a `SIGALRM` handler; a regression | async-signal safety, regression tests |

---

## 12. Reviewer's checklist

### Any language

- [ ] Is anything checked and then used in a separate step, during which it can change?
- [ ] Is authorization re-verified at the moment of the action, ideally inside the same write?
- [ ] Are limits, quotas, balances and single-use tokens enforced atomically in the data store?
- [ ] Are requests idempotent by design, or protected by idempotency keys under a unique constraint?
- [ ] Does any operation span several requests or steps that a parallel request could interleave with?

### Native code

- [ ] Any `access()`, `stat()` or `lstat()` followed by `open()` or `exec` on the same path?
- [ ] Any file created in a shared directory without `O_EXCL` or `mkstemp`?
- [ ] Is untrusted shared memory read more than once (double fetch)?
- [ ] Do signal handlers call anything not on the async-signal-safe list?
- [ ] Does privileged code contain data races, which ThreadSanitizer can find in the paths the tests run?
- [ ] Do reference counts saturate or check for overflow, and is object lifetime clear across threads?

### Infrastructure

- [ ] Is `vm.unprivileged_userfaultfd` restricted on multi-tenant hosts?
- [ ] Are `fs.protected_symlinks`, `fs.protected_hardlinks`, `fs.protected_regular` and `fs.protected_fifos` enabled?
- [ ] Is every limit-enforcing endpoint tested with parallel requests?

---

## 13. Glossary

- **TOCTOU / TOCTTOU:** time-of-check-to-time-of-use, a race between validating something and using it, during which the attacker changes what was validated.
- **Double fetch:** privileged code reading attacker-modifiable memory twice, so that the second read can differ from the value that was validated.
- **Confused deputy:** a privileged component tricked into misusing its authority on behalf of someone who shouldn't have it.
- **Limit overrun:** exceeding a limit by racing several requests past a check before any of them updates the counter.
- **Single-packet attack:** delivering many HTTP/2 requests in one TCP packet so that the server processes them nearly simultaneously.
- **Last-byte sync:** withholding the final byte of several requests and then releasing all of the final bytes together.
- **Async-signal-safe:** describes a function that is safe to call from a signal handler, as listed by POSIX.
- **Use-after-free:** using memory after it has been released, often as the result of a lifetime race between two code paths.
- **userfaultfd:** a Linux mechanism for handling page faults in user space, historically abused to stall the kernel mid-operation.
- **Reentrancy:** a function being entered again, by a callback or an external call, before its first invocation has finished.
- **Checks-effects-interactions:** the contract pattern that validates first, updates state second and calls out to other code last.
- **Front-running:** acting on knowledge of a pending transaction by getting one's own transaction ordered before it.

---

## 14. References

- W. S. McPhee, *Operating System Integrity in OS/VS2*, IBM Systems Journal 13(3), 1974
- M. Bishop and M. Dilger, *Checking for Race Conditions in File Accesses*, Computing Systems 9(2), 1996: <https://www.usenix.org/legacy/publications/compsystems/1996/spr_bishop.pdf>
- N. Borisov et al., *Fixing Races for Fun and Profit: How to Abuse atime*, USENIX Security 2005
- D. Tsafrir et al., *Portably Solving File TOCTTOU Races with Hardness Amplification*, FAST 2008: <https://www.usenix.org/legacy/event/fast08/tech/full_papers/tsafrir/tsafrir_html/index.html>
- M. Zalewski, *Delivering Signals for Fun and Profit*, 2001
- Qualys Threat Research Unit, *regreSSHion: RCE in OpenSSH's server, on glibc-based Linux systems (CVE-2024-6387)*, July 2024: <https://www.qualys.com/2024/07/01/cve-2024-6387/regresshion.txt>
- NVD, CVE-2024-6387: <https://nvd.nist.gov/vuln/detail/CVE-2024-6387>
- M. Jurczyk and G. Coldwind, *Identifying and Exploiting Windows Kernel Race Conditions via Memory Access Patterns*, 2013: <https://j00ru.vexillium.org/papers/2013/bochspwn.pdf>
- P. Wang et al., *How Double-Fetch Situations turn into Double-Fetch Vulnerabilities: A Study of Double Fetches in the Linux Kernel*, USENIX Security 2017
- NVD, CVE-2016-5195 (Dirty COW): <https://nvd.nist.gov/vuln/detail/cve-2016-5195>; Dirty COW vulnerability details: <https://github.com/dirtycow/dirtycow.github.io/wiki/VulnerabilityDetails>
- LWN, */dev/userfaultfd* (June 2022, with the history of the 5.11 restriction): <https://lwn.net/Articles/897260/>
- Linux kernel documentation, *Userfaultfd*, `vm.unprivileged_userfaultfd` and *KCSAN*: <https://docs.kernel.org/admin-guide/mm/userfaultfd.html>, <https://docs.kernel.org/admin-guide/sysctl/vm.html>, <https://docs.kernel.org/dev-tools/kcsan.html>
- E. Homakov, *Hacking Starbucks for unlimited coffee*, Sakurity, 2015: <https://sakurity.com/blog/2015/05/21/starbucks.html>
- J. Kettle, *Smashing the state machine: the true potential of web race conditions*, PortSwigger Research, 2023: <https://portswigger.net/research/smashing-the-state-machine>
- J. Kettle, *The single-packet attack: making remote race-conditions 'local'*, 2023: <https://portswigger.net/research/the-single-packet-attack-making-remote-race-conditions-local>
- PortSwigger Web Security Academy, *Race conditions*: <https://portswigger.net/web-security/race-conditions>
- Ethereum documentation, *Smart contract security* (reentrancy, checks-effects-interactions): <https://ethereum.org/en/developers/docs/smart-contracts/security/>
- Linux `openat2(2)` manual page: <https://man7.org/linux/man-pages/man2/openat2.2.html>
- POSIX.1-2024, *Signal Concepts* (async-signal-safe functions): <https://pubs.opengroup.org/onlinepubs/9799919799/>
