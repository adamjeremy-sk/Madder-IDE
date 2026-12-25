# Race Conditions: Concurrency in Code

> **Race conditions guide** · [Index](index.md) · **Concurrency in code** · [Security](security.md) · [Databases and distributed systems](databases-and-distributed-systems.md) · [History and incidents](history-and-incidents.md)

This page explains what a race is inside a single program and how to prevent, find and fix one: the difference between a data race and a race condition, locks and atomics, the C and C++ memory model, deadlock and its relatives, signals, interrupts and `fork`, and the tools that detect races. It defines every term it uses, and its examples are in C and C++.

> Every complete program on this page was compiled with GCC 13.3 or Clang 18.1 and run on x86-64 Linux with two cores, and every output shown is the real output; the shorter fragments were compiled inside small test programs, except the coroutine sketch in [Section 5](#5-a-field-guide-to-race-shapes), whose `task<>` type is not part of the standard library.

---

## Contents

1. [What a race is](#1-what-a-race-is)
2. [Race conditions vs. data races](#2-race-conditions-vs-data-races)
3. [Atomicity, visibility, ordering](#3-atomicity-visibility-ordering)
4. [Why races hide from testing](#4-why-races-hide-from-testing)
5. [A field guide to race shapes](#5-a-field-guide-to-race-shapes)
6. [Synchronization tools](#6-synchronization-tools)
7. [Atomics and the memory model](#7-atomics-and-the-memory-model)
8. [Lock-free programming](#8-lock-free-programming)
9. [Deadlock and its relatives](#9-deadlock-and-its-relatives)
10. [Signals, interrupts and `fork`](#10-signals-interrupts-and-fork)
11. [Finding races](#11-finding-races)
12. [Design principles](#12-design-principles)
13. [Symptom → cause → fix](#13-symptom--cause--fix)
14. [Glossary](#14-glossary)
15. [References](#15-references)

---

## 1. What a race is

A **race condition** is a situation in which the correctness of a system depends on the relative timing or ordering of events it doesn't control, such as which thread runs first, which request arrives first, or whether an interrupt lands between two instructions. If every possible ordering produces an acceptable result there is no bug, but if even one ordering produces a wrong result there is a race, whether or not anyone has ever seen it happen.

A race needs all three of the following ingredients at once:

1. **Concurrency**: two or more things that can make progress at overlapping times, such as threads, processes, interrupt handlers, signal handlers, coroutines, machines or users.
2. **Shared state**: memory, a file, a database row, a network resource or a hardware register that more than one of them can reach.
3. **At least one writer**: if everyone only reads, the order in which they read doesn't matter.

Removing any one of the three removes the race, and most of this page is about removing one of them, or about controlling the ordering when none of them can be removed.

---

## 2. Race conditions vs. data races

The two terms are often used interchangeably, but they mean different things, and in C and C++ the difference decides whether a program has any defined meaning at all.

| | **Data race** | **Race condition** |
|---|---|---|
| Definition | Two threads access the same memory location, at least one writes, at least one access isn't atomic, and nothing orders them (no *happens-before* relation) | The program's correctness depends on timing or interleaving |
| Level | A precise, low-level property of memory accesses | A higher-level property of program logic |
| In C/C++ | **Undefined behavior.** The whole program has no defined meaning. | A logic bug with defined (but wrong) behavior |
| Found by | Dynamic detectors like ThreadSanitizer | Reasoning, testing, model checking. Detectors usually *can't* see it. |

The two overlap, but neither contains the other, as these two cases show:

- **A data race that "looks harmless" is still a bug**: when one thread sets a flag and another polls it without atomics, the compiler may legally assume that no other thread changes the value and transform the code accordingly, and [Section 7.5](#75-the-compiler-reorders-too-a-program-that-hangs) shows a real program that hangs because of this.
- **A race condition can exist without a data race**: every access below is atomic, so there is no data race and ThreadSanitizer stays silent, yet the logic is still broken, because the check and the action are separate operations.

```cpp
std::atomic<long> balance{100};

bool withdraw_broken(long amt) {
    if (balance.load() >= amt) {        // check
        balance.fetch_sub(amt);         // act: another thread may have withdrawn in between
        return true;
    }
    return false;
}
```

Eight threads that each withdrew 30 from a balance of 100, with a `yield()` between check and act to simulate a busy machine, left a negative balance on 16 of 20 runs, most often -50 or -20, and the same program built with `-fsanitize=thread` reported no data race, because there is none. The result shows what a race detector can and cannot see: **it finds data races, not race conditions.**

---

## 3. Atomicity, visibility, ordering

Concurrency bugs break one of three guarantees that programmers tend to assume without noticing: that an operation happens all at once, that a write becomes visible to other threads, and that operations take effect in the order in which they were written.

### 3.1 Atomicity: "this happens all at once"

`counter++` looks like one operation but is actually three, a load of the value, an add of one and a store of the result, so two threads can both load the same old value and both store the same new value, and one increment is lost.

```c
#include <pthread.h>
#include <stdio.h>

#define N 1000000
static long counter = 0;                 /* shared, unprotected */

static void *work(void *arg) {
    (void)arg;
    for (int i = 0; i < N; i++)
        counter++;                       /* load, add, store: not atomic */
    return NULL;
}

int main(void) {
    pthread_t a, b;
    pthread_create(&a, NULL, work, NULL);
    pthread_create(&b, NULL, work, NULL);
    pthread_join(a, NULL);
    pthread_join(b, NULL);
    printf("expected %d, got %ld\n", 2 * N, counter);
    return 0;
}
```

```text
$ gcc -O0 -pthread counter.c -o counter && ./counter && ./counter && ./counter
expected 2000000, got 1031385
expected 2000000, got 1009123
expected 2000000, got 1036769
```

Nearly half the increments vanished and the result differed on every run, which is the **lost update**, the archetypal race; it reappears in [databases, web APIs and distributed systems](databases-and-distributed-systems.md#3-the-lost-update) with the same shape every time: *read, compute, write back*, while someone else writes in between.

### 3.2 Visibility: "when I write it, you'll see it"

Modern CPUs keep values in registers, store buffers and per-core caches, and compilers keep values in registers and skip reloading memory that they believe nobody else changes, so without synchronization there is no guarantee that another thread ever sees a write, or sees it in a timely way.

### 3.3 Ordering: "things happen in the order I wrote them"

Both compilers and CPUs reorder memory operations whenever the reordering is invisible to a *single* thread, but another thread can observe it: writing `data = 42; ready = true;` doesn't guarantee that a thread which sees `ready == true` also sees `data == 42`, unless the program uses the right synchronization ([Section 7](#7-atomics-and-the-memory-model)).

---

## 4. Why races hide from testing

- **The number of interleavings explodes:** two threads executing *n* and *m* atomic steps can interleave in `(n+m)! / (n! m!)` ways, so two threads of just 10 steps each already have 184,756 interleavings, and real programs run billions of steps.
- **The bad window is tiny:** in the counter example it lasts a few nanoseconds, and most runs never hit it until the machine is loaded, the CPU count changes or a different compiler version reorders the code.
- **Observation changes timing:** adding a `printf`, attaching a debugger or building in debug mode alters the timing and often makes the bug disappear, which is why such a bug is called a **Heisenbug**.
- **Hardware matters:** x86 forbids most reorderings, so code that "works" on x86 can fail on ARM servers and phones, which allow far more ([Section 7.4](#74-hardware-reorders-too-a-real-demonstration)).
- **Compilers matter:** code that contains a data race can behave differently at `-O0` and at `-O2`, as [Section 7.5](#75-the-compiler-reorders-too-a-program-that-hangs) shows.

The practical conclusion is that you can't test your way to confidence about concurrency: confidence comes from designs that make races impossible, tools that detect them, and reasoning about every possible interleaving.

---

## 5. A field guide to race shapes

Almost every race in practice takes one of a small number of shapes, and learning to recognize them is most of the work of finding races.

| Shape | Looks like | Example | Fix |
|---|---|---|---|
| **Read-modify-write** | load → compute → store | `counter++`, `balance -= x` | one atomic op (`fetch_add`), a CAS loop, or a lock around the whole sequence |
| **Check-then-act** | test a condition, then act on it | `if (!map.contains(k)) map.insert(k, v)`; `if (balance >= amt) …` | make check and act a single operation (`try_emplace`, CAS, lock held across both) |
| **Publication** | initialize an object, then share a pointer to it | `obj = new T; ready = true;` | release/acquire, a mutex, or a thread-safe handoff (queue, future) |
| **Lazy initialization** | "create on first use" | double-checked locking | `std::call_once`, function-local `static`, or initialize before starting threads |
| **Lifetime** | one thread destroys or frees what another is using | callback runs after its object is deleted | ownership rules, `shared_ptr`/`weak_ptr`, join before destroy, RCU or hazard pointers |
| **Iteration during mutation** | one thread iterates a container while another modifies it | iterator invalidation, torn reads | lock for the whole iteration, copy-on-write snapshots |
| **Signal or interrupt** | an asynchronous handler touches state the main code is using | handler calls `malloc` or `printf` | do the minimum in the handler: set a flag, write to a pipe |
| **Async interleaving** | single-threaded code that yields between steps | `co_await` between reading and writing state | treat every suspension point as a place where state may change |
| **Two-step state machine** | "start", then "finish", assuming nothing happens in between | close a socket while another thread is mid-`read()` | explicit states and transitions under one lock |

### A note on the "single-threaded" races

Races don't need threads: an event loop or a coroutine-based program (Boost.Asio, C++20 coroutines, libuv) runs on a single thread but still interleaves its handlers at every suspension point, as this sketch shows.

```cpp
// Single-threaded, still racy: other handlers run during the co_await.
task<void> rename_user(User& u, std::string new_name) {
    if (co_await name_is_taken(new_name)) co_return;   // check (suspends!)
    u.name = new_name;                                  // act: someone may have taken it meanwhile
    co_await save(u);
}
```

Re-entrancy works the same way, since a callback that calls back into the object that invoked it can see that object in a half-updated state.

---

## 6. Synchronization tools

### 6.1 Mutexes

A **mutex** (mutual-exclusion lock) ensures that only one thread at a time runs the code between `lock()` and `unlock()`, and it also provides visibility and ordering, since everything a thread did before `unlock()` is visible to the next thread after its `lock()`.

```c
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
pthread_mutex_lock(&m);
counter++;
pthread_mutex_unlock(&m);
```

In C++, always use the RAII wrappers, so that an early `return` or an exception can't leave a mutex locked:

```cpp
std::mutex m;
{
    std::lock_guard<std::mutex> g(m);   // unlocks automatically at end of scope
    counter++;
}
```

| C++ type | Use |
|---|---|
| `std::lock_guard` | simplest scoped lock |
| `std::unique_lock` | movable, can unlock early, required by condition variables |
| `std::scoped_lock` | locks **several** mutexes at once, without deadlock (C++17) |
| `std::shared_mutex` + `std::shared_lock` | reader-writer lock: many readers or one writer |
| `std::recursive_mutex` | can be re-locked by the owning thread. Usually a sign the design needs work. |

**A lock protects an invariant, not a variable:** if an account transfer debits one balance and credits another, both updates must happen under the lock and every reader of either balance must take it too, because locking each field separately leaves the invariant ("total money is constant") broken in between.

### 6.2 Condition variables

A **condition variable** lets a thread sleep until some condition on shared state becomes true, and two rules prevent nearly all of its bugs:

1. **Always wait with a predicate**, in a loop, because wakeups can be **spurious** and, by the time the woken thread runs, another thread may have consumed what it was woken for.
2. **Change the state under the mutex** before notifying, or the notification can arrive before the waiter starts waiting, which is called a **lost wakeup**.

```cpp
template <class T> class BlockingQueue {
    std::mutex m_;
    std::condition_variable cv_;
    std::deque<T> q_;
    bool closed_ = false;
public:
    void push(T v) {
        { std::lock_guard g(m_); q_.push_back(std::move(v)); }
        cv_.notify_one();
    }
    void close() {
        { std::lock_guard g(m_); closed_ = true; }
        cv_.notify_all();
    }
    std::optional<T> pop() {
        std::unique_lock lk(m_);
        cv_.wait(lk, [&] { return !q_.empty() || closed_; });  // handles spurious wakeups
        if (q_.empty()) return std::nullopt;
        T v = std::move(q_.front()); q_.pop_front();
        return v;
    }
};
```

### 6.3 One-time initialization

C++ initializes something safely on first use with `std::call_once` or a function-local `static`, as below, and C has `pthread_once` and C11's `call_once` for the same job:

```cpp
std::once_flag g_once;
Config* g_lazy = nullptr;
Config& lazy_config() {
    std::call_once(g_once, [] { g_lazy = new Config{"lazy", 7}; });
    return *g_lazy;
}

Config& lazy_config_static() {
    static Config c{"static", 8};   // since C++11, initialization is thread-safe ("magic statics")
    return c;
}
```

### 6.4 Other building blocks

- **Semaphores** (`std::counting_semaphore` in C++20, POSIX `sem_t`) limit concurrent access to N holders at a time.
- **Latches and barriers** (`std::latch` and `std::barrier`, both C++20) make threads wait until a whole group of them has reached a point.
- **Futures and promises** (`std::future`, `std::promise`, `std::async`) hand a single result from one thread to another, with correct synchronization built in.
- **Thread-local storage** (`thread_local`, C11 `_Thread_local`) gives each thread its own copy of a variable, so that there is nothing to share.
- **Message passing** lets threads own their data and communicate only through queues, and many race-free designs consist of nothing else.
- **Immutability** means that data which never changes after publication can be read by any number of threads without locks.

---

## 7. Atomics and the memory model

### 7.1 What atomics give you

`std::atomic<T>` (C++11) and `_Atomic T` with `<stdatomic.h>` (C11) provide operations that are indivisible and that never form data races:

```cpp
std::atomic<long> counter{0};
counter.fetch_add(1);                  // atomic read-modify-write
long v = counter.load();               // atomic read
counter.store(0);                      // atomic write
long old = counter.exchange(5);        // swap
bool ok = counter.compare_exchange_weak(expected, desired);   // CAS
```

Replacing `long counter` with `std::atomic<long>` (or `_Atomic long` in C) fixes the lost-update example, but atomics alone don't fix check-then-act, which needs a **compare-and-swap (CAS) loop** that retries whenever the value changed in between:

```cpp
bool withdraw(long amt) {
    long cur = balance.load();
    do {
        if (cur < amt) return false;
    } while (!balance.compare_exchange_weak(cur, cur - amt));   // on failure, cur is reloaded
    return true;
}
```

With eight threads each withdrawing 30 from 100, this version let exactly three withdrawals succeed and left a balance of 10 on each of 200 runs, never a negative one, and it ran clean under ThreadSanitizer.

### 7.2 Happens-before, in one page

The C and C++ memory model defines when one thread's writes are guaranteed to be visible to another through the **happens-before** relation, which is built from these rules:

- Within one thread, earlier statements happen before later ones, a relation the standard calls **sequenced-before**.
- A **release** operation on an atomic (or a mutex unlock) **synchronizes with** an **acquire** operation (or a mutex lock) that reads the value it wrote, and happens-before is transitive, so these links chain from thread to thread.

If a write happens before a read, the read sees that write or a later one, but if two conflicting accesses aren't ordered by happens-before and at least one of them isn't atomic, the program contains a **data race**, and its behavior is undefined.

The canonical correct publication pairs a release store with an acquire load:

```cpp
Config* g_config = nullptr;              // plain data
std::atomic<bool> g_ready{false};

void publisher() {
    g_config = new Config{"prod", 42};
    g_ready.store(true, std::memory_order_release);     // everything above is visible...
}
void consumer() {
    while (!g_ready.load(std::memory_order_acquire)) {} // ...once this sees true
    use(g_config->value);                               // guaranteed to see 42
}
```

### 7.3 Memory orders

| Order | Guarantees | Typical use |
|---|---|---|
| `memory_order_seq_cst` (default) | All seq_cst operations appear in one global order that every thread agrees on | Default. Use it unless you've measured a need and can prove the weaker order correct. |
| `memory_order_acquire` / `release` / `acq_rel` | Release-to-acquire synchronization (publication, locks) | Flags, queues, lock implementations |
| `memory_order_relaxed` | Atomicity only: no ordering with other memory | Statistics counters, reference-count *increments* |
| `memory_order_consume` | Intended as a cheaper acquire for dependent loads | **Don't use.** Compilers have long treated it as acquire, and C++26 deprecates it (P3475). |

### 7.4 Hardware reorders too: a real demonstration

The **store-buffering** litmus test starts with `x` and `y` at 0, after which thread A does `x = 1; r1 = y;` and thread B does `y = 1; r2 = x;`. Under **sequential consistency**, where operations are interleaved in some single order, at least one thread must see the other's store, so `r1 == 0 && r2 == 0` is impossible.

On real hardware, however, each core's store can wait in a **store buffer** while the following load reads memory, so both loads can see 0, as 200,000 rounds of the test on an x86-64 machine showed:

```text
relaxed: both read 0 in 70 of 200000 rounds
seq_cst: both read 0 in 0 of 200000 rounds
```

With `memory_order_relaxed` the "impossible" outcome appeared 70 times (the count varies from run to run), while with `seq_cst` the compiler emitted the fence that forbids it, which on x86 is an `mfence` or a locked instruction such as the `xchg` that GCC 13 and Clang 18 both emit for this test. Acquire/release isn't enough for this particular test, which is one of the few patterns that needs seq_cst.

The core of the test is one store and one load in each thread, with `MO` standing for the memory order under test:

```cpp
// Thread A                              // Thread B
x.store(1, MO);                          y.store(1, MO);
r1 = y.load(MO);                         r2 = x.load(MO);
```

Hardware memory models differ in how much of this reordering they allow:

- **x86-64 (TSO, total store order)** allows only the store→load reordering shown above.
- **ARM and POWER** are much weaker, since loads can be reordered with each other, and on POWER, and on ARM before ARMv8 was revised to be multicopy-atomic, a store can even become visible to different cores in different orders, so code with missing synchronization that seems fine on an x86 laptop can fail on ARM servers, phones and Apple silicon.

The language memory model exists so that nobody has to reason about each CPU: code written to the C and C++ model gets the right fences from the compiler for every target.

### 7.5 The compiler reorders too: a program that hangs

```c
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <unistd.h>

static bool stop = false;        /* plain bool: a data race, so undefined behavior */

static void *spin(void *arg) {
    (void)arg;
    unsigned long n = 0;
    while (!stop) n++;           /* compiler may load 'stop' once and loop forever */
    printf("worker saw stop after %lu spins\n", n);
    return NULL;
}

int main(void) {
    pthread_t t;
    pthread_create(&t, NULL, spin, NULL);
    sleep(1);
    stop = true;
    pthread_join(t, NULL);
    return 0;
}
```

```text
$ gcc -O0 -pthread hoist.c -o hoist0 && timeout 3 ./hoist0; echo "exit: $?"
worker saw stop after 3462690151 spins
exit: 0
$ gcc -O2 -pthread hoist.c -o hoist2 && timeout 3 ./hoist2; echo "exit: $?"
exit: 124                                   # hung; killed by timeout
```

At `-O2`, GCC sees that nothing in the loop body writes `stop`, and since a data race would be undefined behavior it may assume that no other thread writes it either, so it reads `stop` once and spins forever, as Clang 18 at `-O2` did too, and the fix is `std::atomic<bool>` or `atomic_bool`, not `volatile`.

### 7.6 `volatile` is not a synchronization tool

In C and C++, `volatile` tells the compiler that every access matters, which is what memory-mapped hardware registers need, but it doesn't make operations atomic, doesn't order them with respect to other variables and doesn't stop the CPU from reordering. Its only legitimate use near concurrency is `volatile sig_atomic_t` for a flag set by a signal handler ([Section 10](#10-signals-interrupts-and-fork)), and Java and C# add to the confusion by using the word `volatile` for something much closer to a C++ atomic.

### 7.7 There are no "benign" data races

It's tempting to leave a race on a statistic or a flag that "can only go one way", but Hans Boehm's 2011 paper *How to miscompile programs with "benign" data races* catalogs how ordinary compiler optimizations turn such code into real bugs: torn reads, reloads that produce values which were never written, invented writes, and the hang above. If two threads touch a variable and one of them writes it, make it atomic, since `memory_order_relaxed` costs almost nothing.

---

## 8. Lock-free programming

**Lock-free** algorithms use atomics, usually CAS, instead of mutexes, and the terms that describe them are progress guarantees:

| Guarantee | Meaning |
|---|---|
| **Blocking** | a thread holding a lock can stop everyone (if it's descheduled, they all wait) |
| **Obstruction-free** | a thread running alone finishes in bounded steps |
| **Lock-free** | at least one thread always makes progress |
| **Wait-free** | every thread finishes in a bounded number of its own steps |

Lock-free code is hard to get right, as two classic traps, the ABA problem and memory reclamation, show:

- **The ABA problem:** a thread reads pointer `A` and is delayed while another thread pops `A`, pops `B`, frees them and pushes a *new* node that happens to reuse `A`'s address, so the first thread's CAS sees `A` again, succeeds and corrupts the structure. The fixes are tagged pointers, which keep a counter beside the pointer and update both with a double-width CAS, and safe memory reclamation.
- **Memory reclamation:** a lock-free structure can't `delete` a node the moment it unlinks it, because another thread may still be reading the node. **Hazard pointers** solve this by having threads publish which nodes they are reading, and **RCU** (read-copy-update) by reclaiming a node only after every reader that might have seen it has finished; both were voted into C++26, as `<hazard_pointer>` and `<rcu>`, and RCU has been used in the Linux kernel since 2002.

**Advice:** use well-tested libraries (concurrent queues, C++20's `std::atomic<std::shared_ptr<T>>`, Folly, libcds, Boost.Lockfree) before writing your own, and remember that a mutex held for a few nanoseconds is usually faster than people expect.

---

## 9. Deadlock and its relatives

Locks fix races but bring failure modes of their own, which aren't races in the strict sense but come from the same root, concurrent access to shared resources, and usually get diagnosed together with them.

### 9.1 Deadlock

In a deadlock, two or more threads each wait forever for a resource that another of them holds, and Coffman, Elphick and Shoshani (1971) identified four conditions that must all hold for one to happen:

1. **Mutual exclusion**: a resource can be held by only one thread at a time.
2. **Hold and wait**: a thread holds one resource while it waits for another.
3. **No preemption**: a resource can't be forcibly taken away from the thread that holds it.
4. **Circular wait**: a cycle of threads exists in which each waits on the next.

Breaking any one of them makes deadlock impossible, and in practice the one to break is **circular wait**:

- **Global lock ordering**: always acquire locks in the same documented order, whether by rank, by address or by account ID.
- **Lock several at once**: `std::scoped_lock lock(from.m, to.m);` uses a deadlock-avoidance algorithm, so `transfer(a, b)` and `transfer(b, a)` running concurrently are safe, and 100,000 transfers in each direction on two threads completed with the total preserved.
- **Don't call unknown code while holding a lock** (callbacks, virtual functions, logging hooks), since there is no knowing what that code locks.
- **Use `try_lock` with backoff** when no lock ordering is possible, releasing whatever is held and retrying after a delay.

ThreadSanitizer detects inconsistent lock ordering even when no deadlock happens during the test: a program that locked `m1` then `m2` in one thread and later `m2` then `m1` in another, with the two threads running strictly one after the other, produced this report:

```text
WARNING: ThreadSanitizer: lock-order-inversion (potential deadlock)
```

### 9.2 Livelock

In a livelock, threads keep changing state in response to each other without making progress, like two people sidestepping each other in a corridor, and a common cause is retry logic without randomized backoff.

### 9.3 Starvation

A thread starves when it never gets a resource because others keep winning it; reader-writer locks can starve writers, and unfair spin locks can starve waiters.

### 9.4 Priority inversion

In a priority inversion, a high-priority task waits for a lock held by a low-priority task, which can't run because medium-priority tasks preempt it, so the high-priority task is effectively demoted below the medium ones. The fix is **priority inheritance**, in which the lock holder temporarily inherits the waiter's priority, or a priority ceiling; POSIX offers `PTHREAD_PRIO_INHERIT`, and the most famous case was NASA's Mars Pathfinder in 1997 ([History and incidents](history-and-incidents.md#mars-pathfinder-1997)).

### 9.5 Lock convoys and contention

When many threads contend for one lock, throughput can collapse, and the fixes include smaller critical sections, sharding the data with one lock per shard, per-thread accumulation with periodic merging, and read-mostly structures such as RCU and copy-on-write snapshots.

---

## 10. Signals, interrupts and `fork`

### 10.1 Signal handlers are the most dangerous concurrency in C

A Unix signal handler can run between any two instructions of the interrupted code, on the same thread, so if the handler calls `malloc` while the main code was halfway through `malloc`, the allocator's internal structures are corrupted. POSIX defines a short list of **async-signal-safe** functions, such as `write`, `_exit`, `sigaction` and `kill`, that a handler may call, and `printf`, `malloc`, `free`, `syslog` and anything that takes a lock aren't on it.

This isn't theoretical: in 2024 the "regreSSHion" vulnerability (CVE-2024-6387) gave unauthenticated attackers remote root on OpenSSH's server because a `SIGALRM` handler called `syslog()`, which on glibc can call `malloc` and `free`, and the [Security](security.md#regresshion-cve-2024-6387) page has the details.

Two patterns are safe in a handler, setting a flag that the main loop checks and the self-pipe trick, which wakes an event loop:

```c
/* 1. Set a flag; check it in the main loop. */
static volatile sig_atomic_t got_sigterm = 0;
static void on_term(int sig) { (void)sig; got_sigterm = 1; }

/* 2. The self-pipe trick: wake an event loop. */
static int wake_pipe[2];                       /* created with pipe2(O_NONBLOCK|O_CLOEXEC) */
static void on_signal(int sig) {
    int saved = errno;                         /* handlers must preserve errno */
    unsigned char b = (unsigned char)sig;
    (void)write(wake_pipe[1], &b, 1);          /* write() is async-signal-safe */
    errno = saved;
}
/* The main loop poll()s wake_pipe[0] and does the real work (logging, cleanup)
   in normal context, where malloc, locks and stdio are all safe. */
```

On Linux, `signalfd` is better still, since it turns signals into readable file-descriptor events with no handler at all, and a multithreaded program should block signals in all of its threads and handle them in one dedicated thread with `sigwait`.

### 10.2 Interrupt handlers (embedded)

On microcontrollers, an interrupt service routine (ISR) races with the main loop in the same way: a 32-bit variable on an 8-bit or 16-bit MCU is written in several instructions, so the main loop can read half an update. Use the platform's atomic types, briefly disable interrupts around multi-word accesses, or use single-producer/single-consumer ring buffers with correct ordering, because `volatile` alone isn't enough.

### 10.3 `fork` in a multithreaded program

`fork()` copies only the calling thread, so if another thread held a lock (in `malloc`, in stdio, in your logger) at that instant, the child inherits that lock, held forever by a thread that doesn't exist. POSIX therefore says that after `fork()` in a multithreaded program the child may call only async-signal-safe functions until it calls `exec`, so prefer `posix_spawn`, or `fork` immediately followed by `exec`, since `pthread_atfork` handlers exist but are hard to get right.

---

## 11. Finding races

### 11.1 ThreadSanitizer (TSan)

ThreadSanitizer is built into GCC and Clang and instruments memory accesses and synchronization to find data races, lock-order inversions, and misuse such as unlocking a mutex from the wrong thread:

```bash
gcc   -O1 -g -fsanitize=thread -pthread prog.c   -o prog
clang++ -O1 -g -fsanitize=thread -pthread prog.cpp -o prog
```

On the counter example, the GCC build reported the race below (trimmed), placing both accesses on line 9, the loop header, where Clang's build names line 10, the increment itself:

```text
WARNING: ThreadSanitizer: data race (pid=19012)
  Write of size 8 at 0x55ed30144018 by thread T1:
    #0 work /tmp/races/counter.c:9
  Previous read of size 8 at 0x55ed30144018 by thread T2:
    #0 work /tmp/races/counter.c:9
  Location is global 'counter' of size 8
```

ThreadSanitizer's strengths and limits come down to four points:

- It detects races that occur during the run, even if they didn't cause a visible failure, but it can't find races in code paths that the test didn't execute.
- It slows a program down roughly 5–15× and uses 5–10× more memory, so run it in CI on the concurrent tests and under realistic load.
- It doesn't find race conditions without data races, as the atomic `withdraw_broken` above showed by passing cleanly.
- Mixing instrumented and uninstrumented code, or using custom synchronization that it can't see (hand-written assembly, some lock-free tricks), causes false reports, and TSan has annotations for these cases.

### 11.2 Clang Thread Safety Analysis (static)

Given annotations that say which mutex guards which data, Clang checks the locking at compile time, on every path and not just on the ones that the tests run:

```cpp
#include <mutex>
class __attribute__((capability("mutex"))) Mutex {
    std::mutex m_;
public:
    void lock()   __attribute__((acquire_capability())) { m_.lock(); }
    void unlock() __attribute__((release_capability())) { m_.unlock(); }
};
class Counter {
    Mutex mu_;
    long value_ __attribute__((guarded_by(mu_))) = 0;
public:
    void inc_ok()  { mu_.lock(); ++value_; mu_.unlock(); }
    void inc_bad() { ++value_; }            // forgot the lock
};
```

```text
$ clang++ -std=c++20 -Wthread-safety -fsyntax-only tsa.cpp
tsa.cpp:13:24: warning: writing variable 'value_' requires holding mutex 'mu_' exclusively [-Wthread-safety-analysis]
```

Clang's documentation supplies a header that wraps these attributes in macros (`GUARDED_BY`, `REQUIRES`, `ACQUIRE`), Chromium and Abseil ship their own (`GUARDED_BY`, `EXCLUSIVE_LOCKS_REQUIRED`, which Abseil prefixes with `ABSL_`), and because the analysis runs entirely at compile time, it adds nothing to the program's running time.

### 11.3 Other tools

| Tool | Kind | Notes |
|---|---|---|
| **Helgrind**, **DRD** (Valgrind) | dynamic, binary instrumentation | no recompilation; slower than TSan |
| **KCSAN** | dynamic, Linux kernel | watchpoint-based data-race detector, in mainline since Linux 5.8 (2020) |
| **rr** (record and replay) | debugging | records a failing run for deterministic replay. `rr record --chaos` randomizes scheduling to provoke rare interleavings. |
| **GenMC**, **CDSChecker**, **Relacy** | model checkers for C/C++11 atomics | explore *all* interleavings and weak-memory behaviors of small tests |
| **TLA+**, **Spin**, **P** | design-level model checking | verify a protocol or algorithm before writing code |
| **herd7 / litmus tests** | memory-model tools | check what a CPU or language model allows for small programs |
| Static analyzers (Coverity, Infer's RacerD, and others) | static | find likely races and lock misuse across large codebases |

### 11.4 Making races show up in tests

- Run more threads than cores, and run tests under CPU load (`stress-ng`), so that threads get preempted at random points.
- Inject `sched_yield()` or tiny random sleeps at suspicious points in test builds, such as between a check and an act.
- Pin threads to different cores, and to the *same* core, with `taskset`, to vary the timing.
- Repeat tests thousands of times (`--gtest_repeat`, loops in CI), since a window that one run misses may be hit on a later one.
- Test on ARM as well as on x86 if the code ships there, because weak-memory bugs often never appear on x86.

---

## 12. Design principles

1. **Don't share mutable state if you can avoid it**: confine data to one thread, pass messages, or share immutable snapshots.
2. **When you must share, protect invariants, not variables**: decide which lock guards which data, write it down or annotate it, and hold the lock for the whole operation that maintains the invariant.
3. **Make check-and-act one operation**, whether a CAS, an atomic container operation or a lock held across both.
4. **Prefer simple, coarse locking first**, and measure before fine-graining or going lock-free, since a mutex held briefly is usually faster than people expect.
5. **Keep critical sections short but complete**, with no I/O, callbacks or unknown code under a lock, but never with an invariant split across two critical sections.
6. **Use RAII** for every lock, so that there are no manual `unlock` calls for an early `return` or an exception to skip.
7. **Use `seq_cst` atomics by default**, and weaker orders only with a proof and a reason.
8. **Treat all data races as bugs**, including the "benign" ones, since ordinary optimizations can turn any of them into a real failure ([Section 7.7](#77-there-are-no-benign-data-races)).
9. **Establish a global lock order**, and enforce it with tools such as ThreadSanitizer, which reports an inconsistent order even when no deadlock occurs.
10. **Do almost nothing in signal handlers**, and in threaded programs call nothing but `exec` after `fork`.
11. **Join or stop threads before destroying what they use**, which `std::jthread` (C++20) does by joining automatically, with cooperative cancellation through `std::stop_token`.
12. **Run ThreadSanitizer and Clang Thread Safety Analysis in CI**, since the first finds the data races that a test run hits and the second checks every path at compile time.

---

## 13. Symptom → cause → fix

| Symptom | Likely cause | Fix |
|---|---|---|
| Totals slightly too low; counts drift | lost update on read-modify-write | atomic RMW, or lock the whole sequence |
| Occasionally negative balances, duplicate IDs, over-allocated resources | check-then-act | CAS loop, single atomic operation, lock across check and act |
| Crash or garbage reading an object another thread just created | unsafe publication | release/acquire, mutex, or a future/queue handoff |
| Works at `-O0`, hangs or misbehaves at `-O2` | data race the optimizer exploited | atomics (not `volatile`) |
| Works on x86, fails on ARM | missing ordering (weak memory) | correct memory orders or stronger synchronization |
| Program freezes with threads blocked in `lock()` | deadlock | lock ordering, `scoped_lock`, no callbacks under locks |
| High CPU, no progress | livelock, or spinning on a flag that never changes | backoff with jitter, atomics for flags |
| Rare heap corruption, crashes in `malloc` from a signal | async-signal-unsafe calls in a handler | self-pipe, `signalfd`, flag-only handlers |
| Child process hangs right after `fork` | lock held by a thread that doesn't exist in the child | `posix_spawn`, or `exec` immediately |
| Use-after-free in callbacks or on shutdown | lifetime race | ownership model, `weak_ptr`, join before destroy |
| Bug disappears under the debugger or with logging | timing-dependent race (Heisenbug) | TSan, rr chaos mode, model checking |

---

## 14. Glossary

- **Race condition:** a defect in which correctness depends on the uncontrolled timing or ordering of events such as thread scheduling, request arrival or signal delivery.
- **Data race:** unsynchronized conflicting accesses to one memory location, at least one of them a write and at least one non-atomic, which in C and C++ is undefined behavior.
- **Critical section:** code that must not run concurrently with certain other code that touches the same shared state.
- **Mutual exclusion:** the guarantee that at most one thread is inside a given critical section at any time.
- **Atomic operation:** an operation that other threads observe either completely or not at all, never half done.
- **CAS (compare-and-swap):** an atomic operation that means "if the value is still X, replace it with Y" and reports whether it did.
- **Happens-before:** the memory-model relation which guarantees that one operation's effects are visible to another.
- **Acquire / release:** paired memory orders that create happens-before between two threads when an acquire reads what a release wrote.
- **Sequential consistency:** the property that all operations appear in one interleaved order consistent with each thread's program order.
- **Memory barrier / fence:** an instruction that restricts how the CPU or the compiler may reorder memory operations around it.
- **Deadlock / livelock / starvation / priority inversion:** failures to make progress, described in [Section 9](#9-deadlock-and-its-relatives).
- **ABA problem:** a CAS that succeeds because a value changed from A to B and back to A while the thread wasn't looking.
- **Hazard pointer / RCU:** safe memory-reclamation schemes that let lock-free data structures free nodes that other threads might still be reading.
- **Async-signal-safe:** describes a function that may safely be called from a signal handler, as listed by POSIX.
- **Heisenbug:** a bug that changes or disappears when someone tries to observe it with a debugger, logging or a debug build.

---

## 15. References

- ISO C++ standard, [intro.races] and [atomics]; ISO C11, 5.1.2.4 *Multi-threaded executions and data races*
- H.-J. Boehm and S. V. Adve, *Foundations of the C++ Concurrency Memory Model*, PLDI 2008
- H.-J. Boehm, *How to miscompile programs with "benign" data races*, HotPar 2011
- P. Sewell et al., *x86-TSO: A Rigorous and Usable Programmer's Model for x86 Multiprocessors*, CACM 2010
- C. Pulte et al., *Simplifying ARM Concurrency: Multicopy-Atomic Axiomatic and Operational Models for ARMv8*, POPL 2018: <https://www.cl.cam.ac.uk/~pes20/armv8-mca/>
- E. G. Coffman, M. Elphick, A. Shoshani, *System Deadlocks*, ACM Computing Surveys, 1971
- A. Williams, *C++ Concurrency in Action*, 2nd ed., Manning, 2019
- P. E. McKenney, *Is Parallel Programming Hard, And, If So, What Can You Do About It?* (free online book): <https://mirrors.edge.kernel.org/pub/linux/kernel/people/paulmck/perfbook/perfbook.html>
- K. Serebryany and T. Iskhodzhanov, *ThreadSanitizer: data race detection in practice*, WBIA 2009
- Clang documentation, *ThreadSanitizer* and *Thread Safety Analysis*: <https://clang.llvm.org/docs/ThreadSafetyAnalysis.html>
- Chromium, `base/thread_annotations.h`: <https://chromium.googlesource.com/chromium/src/+/main/base/thread_annotations.h>
- Linux kernel documentation, *The Kernel Concurrency Sanitizer (KCSAN)*: <https://docs.kernel.org/dev-tools/kcsan.html>
- M. M. Michael et al., *P2530R3: Hazard Pointers for C++26*; P. McKenney et al., *P2545: Read-Copy Update (RCU)*; H. Boehm, *P3475R2: Defang and deprecate memory_order::consume*: <https://open-std.org/jtc1/sc22/wg21/docs/papers/>
- POSIX.1-2024, *Signal Concepts* (list of async-signal-safe functions) and `fork()` rationale: <https://pubs.opengroup.org/onlinepubs/9799919799/>
- rr project: <https://rr-project.org/>
- GenMC model checker: <https://github.com/MPI-SWS/genmc>
