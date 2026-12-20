# Race Conditions: History and Incidents

> **Race conditions guide** · [Index](index.md) · [Concurrency in code](concurrency-in-code.md) · [Security](security.md) · [Databases and distributed systems](databases-and-distributed-systems.md) · **History and incidents**

This page traces race conditions from the relay and logic circuits of the 1950s to today's cloud control planes. It covers where the term came from, how the theory of mutual exclusion developed, how memory models were standardized, how security researchers and tool builders took up the problem, and which real-world failures races have caused. It defines the terms it uses and assumes no other page of the guide.

---

## Contents

1. [Races in 60 seconds](#1-races-in-60-seconds)
2. [Before software: races in circuits (1950s)](#2-before-software-races-in-circuits-1950s)
3. [Multiprogramming and the birth of mutual exclusion (1960s)](#3-multiprogramming-and-the-birth-of-mutual-exclusion-1960s)
4. [Structuring concurrency (1970s)](#4-structuring-concurrency-1970s)
5. [Time, order and consistency (1978–1981)](#5-time-order-and-consistency-19781981)
6. [Security discovers the race (1974–2005)](#6-security-discovers-the-race-19742005)
7. [When races hurt people and markets](#7-when-races-hurt-people-and-markets)
8. [The memory-model era (1990s–2020s)](#8-the-memory-model-era-1990s2020s)
9. [The tools era (1997–today)](#9-the-tools-era-1997today)
10. [The distributed turn](#10-the-distributed-turn)
11. [Modern security races (2013–2025)](#11-modern-security-races-20132025)
12. [Timeline](#12-timeline)
13. [What history teaches](#13-what-history-teaches)
14. [References](#14-references)

---

## 1. Races in 60 seconds

A **race condition** exists when a system's correctness depends on the relative timing of events it doesn't control, such as which thread runs first, whether a signal arrives between two instructions, or which of two web requests a server processes first. The classic example is two threads that both do "read counter, add one, write counter": if both read before either writes, one increment is lost.

Four related terms appear throughout this history:

- **Mutual exclusion** means making sure that only one party at a time is inside a **critical section**.
- A **data race**, in modern C, C++ and Java terms, is a pair of unsynchronized conflicting memory accesses, a precisely defined subset of race conditions.
- **TOCTOU** (time-of-check-to-time-of-use) means checking something and then acting on it while it can change in between.
- A **deadlock** is a set of parties waiting on each other forever, which is often the price of fixing races with locks.

---

## 2. Before software: races in circuits (1950s)

The word "race" first referred to electrical signals. In a logic circuit, a change at one input can travel to an output along paths of different lengths, and if two signals "race" each other and the slower one arrives late, the output can briefly take a wrong value, a **glitch** or **hazard**, which can become permanent if the circuit has memory.

The term was in use by 1954, when David A. Huffman, later famous for Huffman coding, used it in his MIT doctoral work *The Synthesis of Sequential Switching Circuits*, and circuit designers came to distinguish two kinds:

- **Critical races**, in which the final state depends on which signal wins, and
- **Non-critical races**, in which the outcome is the same either way.

That distinction survives intact in software, where a race is only a *bug* if some ordering produces a wrong result.

A deeper hardware problem came to wide attention in the early 1970s. When a circuit must decide which of two nearly simultaneous signals came first (an **arbiter**) or sample an input that changes right at a clock edge (a **synchronizer**), it can enter a **metastable** state, balanced between 0 and 1 for an unpredictable time. Chaney and Molnar's 1973 paper *Anomalous Behavior of Synchronizer and Arbiter Circuits* demonstrated it experimentally, and its lesson, that deciding "who came first" can't be done with certainty in bounded time, returns in different forms in distributed systems.

---

## 3. Multiprogramming and the birth of mutual exclusion (1960s)

### Interrupts make programs concurrent

Once computers could interrupt a running program to service I/O, and **multiprogramming** systems ran several jobs at once, programmers faced shared data touched by code that could be suspended at any instruction. Early operating systems relied on disabling interrupts around critical code, which works only on a single processor and only in privileged code.

### Dijkstra and Dekker

Edsger W. Dijkstra turned the problem into a field of study:

- In his 1965 manuscript **EWD123, *Cooperating Sequential Processes***, Dijkstra presented a correct mutual-exclusion algorithm for two processes that used only ordinary reads and writes, crediting it to his colleague, the mathematician Theodorus Dekker, and **Dekker's algorithm** is the first known correct software solution to the two-process problem. The same manuscript presented **semaphores**, with operations P and V (from Dutch words), as a cleaner primitive, which Dijkstra had first written up in Dutch in an earlier manuscript, EWD74, *Over seinpalen*.
- Also in 1965, Dijkstra's one-page CACM paper ***Solution of a Problem in Concurrent Programming Control*** solved mutual exclusion for *N* processes, and Leslie Lamport's Turing Award lecture dates the computer science of concurrency from it.
- Dijkstra posed the **dining philosophers** problem in 1965 as an exercise about deadlock and starvation, and Tony Hoare later gave it its familiar form.
- His THE multiprogramming system, described in 1968, used semaphores and a layered structure to manage concurrency.

The vocabulary of critical sections, mutual exclusion and semaphores comes from this period.

### Deadlock gets a theory

As systems added locks they started freezing, and Dijkstra's **banker's algorithm** (mid-1960s) avoided deadlock by refusing any resource request that could lead to an unsafe state. In 1971, Coffman, Elphick and Shoshani published *System Deadlocks*, which set out the four conditions still taught today: mutual exclusion, hold-and-wait, no preemption and circular wait.

---

## 4. Structuring concurrency (1970s)

Semaphores worked but were easy to misuse, since a missing `V` deadlocks and a missing `P` races, so the 1970s produced higher-level structures:

- **Monitors:** Per Brinch Hansen (1973) and C. A. R. Hoare (*Monitors: An Operating System Structuring Concept*, CACM 1974) proposed bundling shared data with the procedures that access it, plus condition variables, so that mutual exclusion becomes automatic. Brinch Hansen's **Concurrent Pascal** (1975) built monitors into a language, and Java's `synchronized` methods with `wait` and `notify`, like C++'s mutex-plus-condition-variable idiom, descend directly from them.
- **Lamport's bakery algorithm (1974):** Leslie Lamport's solution works like taking a numbered ticket at a bakery counter, and it works even when a read that overlaps a write returns an arbitrary value, so it doesn't require reads and writes of shared memory to be atomic.
- **Communicating Sequential Processes (1978):** Hoare's CSP proposed a different philosophy, with no shared memory at all, just processes communicating over channels. Occam, Go's goroutines and channels, and Erlang, whose message-send operator `!` comes from CSP, follow this lineage, and Go's motto "share memory by communicating" is CSP's idea.

---

## 5. Time, order and consistency (1978–1981)

- ***Time, Clocks, and the Ordering of Events in a Distributed System* (1978):** Lamport showed that a distributed system has no single "now", that events are only partially ordered by **happens-before**, an idea that later became the backbone of programming-language memory models, and that **logical clocks** can assign consistent timestamps. The paper is one of the most cited in computer science.
- **Sequential consistency (1979):** in *How to Make a Multiprocessor Computer That Correctly Executes Multiprocess Programs*, Lamport defined **sequential consistency**, under which the result is as if all operations ran in *some* single interleaved order that respects each processor's program order. Most programmers' intuition assumes it, but most real hardware doesn't provide it, and the gap became a problem that lasted decades ([Section 8](#8-the-memory-model-era-1990s2020s)).
- **Peterson's algorithm (1981):** Gary Peterson published a much simpler two-process mutual-exclusion algorithm, now the standard teaching example, and on modern hardware it's also a standard demonstration of failure, because without memory fences store buffers break it.

---

## 6. Security discovers the race (1974–2005)

- **1974:** W. S. McPhee's paper *Operating System Integrity in OS/VS2*, in the *IBM Systems Journal*, described the **time-of-check-to-time-of-use (TOCTTOU)** problem: when there is an interval between a validity check and the operation it guards, a concurrent task can change the checked data in between, so the system performs an invalid operation.
- **1970s:** government-funded studies of operating-system security flaws, the RISOS project and the *Protection Analysis* reports, catalogued "inconsistent parameter validation" and timing flaws as recurring classes of vulnerability.
- **1980s–1990s:** Unix's world-writable `/tmp`, setuid programs and the `access()`/`open()` idiom made **file-system TOCTOU** races a standard technique for escalating privilege.
- **1996:** Matt Bishop and Michael Dilger's *Checking for Race Conditions in File Accesses* formalized TOCTTOU "binding flaws" and built a static tool to find them.
- **2004–2005:** Dean and Hu proposed a probabilistic fix for `access()`/`open()` races, which Borisov, Johnson, Sastry and Wagner defeated with **filesystem mazes** that slow the victim's path resolution so that the attacker wins reliably, teaching that any race window that exists can be widened ([Security](security.md#9-how-attackers-win-races)).

---

## 7. When races hurt people and markets

Races have killed patients, blacked out a region, disrupted the opening of Facebook's IPO and taken down cloud services for hours, and the following six cases show the range.

### Therac-25 (1985–1987)

The Therac-25 radiation therapy machine delivered massive overdoses in six known accidents between 1985 and 1987, several of them fatal. Nancy Leveson and Clark Turner's 1993 investigation in *IEEE Computer* found that earlier models had hardware interlocks while the Therac-25 relied on software. One failure involved a race between the operator's data entry and the machine's setup task: if an experienced operator corrected the treatment mode quickly, within about eight seconds while the machine was still setting up, the edit could be accepted on screen but not applied to the hardware. A separate flaw involved a one-byte counter that wrapped to zero and so skipped a safety check. The case became the standard teaching example for safety-critical software, showing that races in "rare" timing windows become certain once skilled users get fast, and that software can't silently replace hardware safety.

### Mars Pathfinder (1997)

Days after landing on Mars in July 1997, NASA's Pathfinder lander began resetting itself because of a **priority inversion** in its VxWorks real-time system. A low-priority meteorological task held a mutex protecting a shared information bus, a high-priority bus-management task blocked on that mutex, and medium-priority tasks kept preempting the low-priority holder until a watchdog noticed the high-priority task missing its deadline and reset the system. Engineers reproduced the fault on a ground replica and fixed it by remotely enabling priority inheritance on the mutex. Strictly speaking it was a scheduling hazard rather than a data race, but it's the classic illustration of how locking interacts with timing ([Concurrency in code](concurrency-in-code.md#94-priority-inversion)).

### The Northeast blackout (2003)

On August 14, 2003, a blackout spread across the northeastern United States and Ontario and affected about 50 million people. Among its causes, the US–Canada task force found that the alarm system in FirstEnergy's control room in Ohio had silently failed, so operators didn't learn that overloaded lines had sagged into trees. After weeks of auditing about a million lines of C and C++ in GE Energy's XA/21 energy management system, engineers traced the alarm failure to a race condition triggered by a particular combination of events, which stalled alarm processing for over an hour. The race wasn't the only cause, since tree trimming, operator training and communication between utilities also failed, but it removed the warning that might have contained the event.

### Nasdaq and the Facebook IPO (2012)

On May 18, 2012, Nasdaq's opening "cross" for Facebook's IPO, the auction that sets the first price, didn't complete on time. The IPO Cross application computed the price and then ran a validation check that the orders it had used still matched the matching engine's. A flood of cancellations kept arriving during the calculation, which normally took one to two milliseconds but took 20 that morning, so each validation failed and triggered a recalculation, again and again. Nasdaq's own post-mortem called the problem a race condition, and its workaround of switching to a backup system without the check left out orders entered in the meantime. In 2013 the SEC fined Nasdaq $10 million over its handling of the IPO, and the firm also paid compensation to its members, in a vivid example of check-then-act with retry degrading into a livelock under load.

### GitHub (2018)

On October 21, 2018, a 43-second loss of connectivity between GitHub's US East Coast network hub and its primary US East Coast data center led its failover tooling to promote replicas on the West Coast. Writes then landed in both data centers, and reconciling the **split brain** left the site degraded for 24 hours and 11 minutes. Distributed systems are made of races between failure detectors, failover automation and in-flight writes ([Databases and distributed systems](databases-and-distributed-systems.md#11-leader-election-and-split-brain)).

### AWS us-east-1 (2025)

On October 19–20, 2025, a large part of Amazon Web Services' US-East-1 region failed for roughly 15 hours, and AWS's post-event summary traced the failure to a latent race condition in the automation that manages DNS records for DynamoDB. Independent "enactor" processes applied DNS plans, and one of them fell far behind and applied an old plan over a newer one. At nearly the same moment another enactor's cleanup step deleted the plans it considered stale, including the one now in effect, which left an empty DNS record for `dynamodb.us-east-1.amazonaws.com` that the automation couldn't repair on its own. Because so many AWS services depend on DynamoDB, the failure cascaded through EC2 and load balancers to thousands of customers, and AWS disabled the automation worldwide until it could fix the race ([Databases and distributed systems](databases-and-distributed-systems.md#15-control-plane-and-automation-races)).

These incidents share a pattern: **the race sat dormant for a long time, then a rare combination of load and timing triggered it, and its effects spread far beyond the component where it lived.**

---

## 8. The memory-model era (1990s–2020s)

Lamport's sequential consistency was the intuitive model, but hardware designers chasing performance with caches, store buffers and out-of-order execution built machines that didn't provide it, and languages had to catch up:

- **Weak hardware:** IBM POWER, SPARC's relaxed modes and especially **DEC Alpha** (1992) allowed surprising reorderings, and Alpha could even reorder *dependent* loads, a quirk that shaped the Linux kernel's barrier macros for decades.
- **x86 is "mostly strong":** it took until 2009–2010 for researchers (Sewell, Owens and colleagues) to publish **x86-TSO**, a precise model of what Intel and AMD processors actually do, in which store buffers let even x86 move a later load ahead of an earlier store.
- **Java first:** Java (1995) was the first widely used language to try to define what threads see in shared memory, and its original memory model turned out to be broken, forbidding common compiler optimizations while still failing to guarantee safe idioms such as double-checked locking. **JSR-133** rewrote it for Java 5 (2004) around happens-before and the promise of **sequential consistency for data-race-free programs** (Manson, Pugh and Adve, POPL 2005).
- ***Threads Cannot Be Implemented as a Library* (2005):** Hans Boehm's PLDI paper argued that C and C++, which treated threads as a library (pthreads), couldn't guarantee correct concurrent programs, because compilers could legally transform code in ways that broke them, so the language itself had to define threads and memory.
- **C++11 and C11 (2011):** following Boehm and Adve's *Foundations of the C++ Concurrency Memory Model* (PLDI 2008), both languages gained `std::thread` and `<threads.h>`, atomics, memory orders, and a formal definition of a **data race** as undefined behavior, on the principle that data-race-free programs behave sequentially consistently while experts get weaker orders for performance.
- **Linux:** the kernel kept its own informal rules in `memory-barriers.txt` for years, and in 2018 a formal **Linux Kernel Memory Model (LKMM)**, executable with the `herd7` tool, was added to the kernel's `tools/memory-model` directory.
- **Ongoing repair:** C++'s `memory_order_consume` proved unimplementable as specified, compilers treated it as acquire, and C++26 deprecates it (P3475). C++26 also adds **hazard pointers** and **RCU**, safe memory-reclamation techniques for lock-free code that came from industry, RCU having been used in the Linux kernel since 2002.

---

## 9. The tools era (1997–today)

Race detection moved from research into everyday developer tooling:

| Year | Tool or idea | Significance |
|---|---|---|
| 1997 | **Eraser** (Savage et al., SOSP) | the **lockset** algorithm: warn when a shared variable isn't consistently protected by a common lock |
| 2000s | **Helgrind**, **DRD** (Valgrind) | dynamic race detection for ordinary Linux binaries |
| 2008 | **CHESS** (Microsoft Research) | systematic exploration of thread schedules to reproduce concurrency bugs |
| 2009 | **ThreadSanitizer v1** (Google) | Valgrind-based hybrid detector, used to find thousands of races |
| 2012–2013 | **ThreadSanitizer v2** | compiler instrumentation in LLVM 3.2 (2012) and GCC 4.8 (2013); practical for large C++ codebases |
| 2013 | **Go race detector** (Go 1.1) | built on TSan's runtime and exposed as a simple `-race` flag |
| 2013 | **Jepsen** (Kyle Kingsbury) | black-box testing of distributed databases under partitions, exposing lost writes and broken isolation |
| 2015 | **Rust 1.0** | ownership and the `Send`/`Sync` traits rule out data races in safe code at compile time ("fearless concurrency") |
| 2015 | **TLA+ at Amazon** | a widely read CACM paper describes model-checking designs of AWS systems and finding subtle bugs |
| 2020 | **KCSAN** (Linux 5.8) | a data-race detector for the Linux kernel, continuously fuzzed by syzbot |

Static approaches matured alongside these tools, among them Clang's **Thread Safety Analysis**, which checks lock annotations at compile time, Facebook's (now Meta's) **RacerD** in Infer, and formal tools for weak memory models such as herd7 and GenMC.

---

## 10. The distributed turn

As systems spread across machines, races moved from memory to networks and databases:

- **Database isolation:** Jim Gray and colleagues' *Granularity of Locks and Degrees of Consistency* (1976) defined levels of isolation that the SQL standard later codified, and Berenson and colleagues' 1995 *A Critique of ANSI SQL Isolation Levels* showed that the standard's definitions were ambiguous and identified anomalies such as **write skew**, which the widely used **snapshot isolation** permits.
- **Serializable snapshot isolation:** Cahill, Röhm and Fekete (SIGMOD 2008) showed how to detect the dangerous patterns cheaply, and PostgreSQL 9.1 (2011) shipped their method as its `SERIALIZABLE` level.
- **Eventual consistency:** Amazon's **Dynamo** paper (2007) popularized eventually consistent stores, which trade ordering guarantees for availability, so the applications built on them inherit races between replicas.
- **CAP and partitions:** Eric Brewer's conjecture (2000), proved by Gilbert and Lynch (2002), framed the trade-off between consistency and availability during network partitions.
- **Clocks:** Google's **Spanner** (2012) used GPS and atomic clocks (**TrueTime**) to bound clock uncertainty and order transactions globally.
- **Distributed locks:** Martin Kleppmann's 2016 essay *How to do distributed locking* argued that lock services with timeouts can't by themselves prevent two clients from acting as the holder at once, and it popularized **fencing tokens** as the remedy.
- **Cloud storage:** Amazon S3 moved from eventual to **strong read-after-write consistency** in December 2020, removing a long-standing source of application races.

---

## 11. Modern security races (2013–2025)

- **Double fetches (2013):** Google's Mateusz Jurczyk and Gynvael Coldwind built **Bochspwn**, which instrumented whole operating systems running in the Bochs emulator to spot kernels reading the same user-memory value twice, a TOCTOU between a kernel and a user thread that changes the value in between. They reported 89 such cases in the Windows kernel to Microsoft, which by April 2013 had fixed 36 of them as elevation-of-privilege flaws.
- **Starbucks gift cards (2015):** Egor Homakov showed that sending two balance transfers at the same moment from two browser sessions could move the same $5 twice, creating money from nothing, and the case became a widely cited illustration of web race conditions.
- **Dirty COW (2016):** CVE-2016-5195, a race in the Linux kernel's copy-on-write handling, let unprivileged users write to read-only files after being present for about nine years, and it was exploited in the wild ([Security](security.md#dirty-cow-cve-2016-5195)).
- **Single-packet attack (2023):** PortSwigger's James Kettle presented *Smashing the State Machine* at Black Hat USA, showing how to pack many HTTP/2 requests into one TCP packet so that they arrive within about a millisecond of each other, which made remote web races nearly as easy to trigger as local ones.
- **regreSSHion (2024):** Qualys found CVE-2024-6387, unauthenticated remote code execution as root in OpenSSH's server on glibc-based Linux, caused by a signal handler calling functions that aren't async-signal-safe, and it was a regression, since a 2006 fix (CVE-2006-5051) had been accidentally undone in 2020 ([Security](security.md#regresshion-cve-2024-6387)).
- **Container runtimes (2019–2025):** repeated symlink-exchange races in Docker and runc showed that path resolution inside attacker-controlled file systems must be done atomically, and that work drove the Linux `openat2()` system call (2020).

---

## 12. Timeline

| Year | Event |
|---|---|
| 1954 | Huffman's thesis on sequential switching circuits uses "race" for competing signals |
| 1965 | Dijkstra's EWD123 presents Dekker's algorithm and semaphores; *Solution of a Problem in Concurrent Programming Control* (N processes); dining philosophers posed |
| 1968 | THE multiprogramming system described |
| 1971 | Coffman, Elphick and Shoshani: four conditions for deadlock |
| 1973 | Chaney and Molnar demonstrate metastability in arbiters and synchronizers |
| 1974 | Hoare's monitors paper; Lamport's bakery algorithm; McPhee describes TOCTTOU |
| 1975 | Brinch Hansen's Concurrent Pascal |
| 1978 | Lamport's *Time, Clocks*; Hoare's CSP |
| 1979 | Lamport defines sequential consistency |
| 1981 | Peterson's algorithm |
| 1985–87 | Therac-25 accidents |
| 1992 | DEC Alpha ships with a very weak memory model |
| 1995 | Java ships with built-in threads; Berenson et al. critique SQL isolation levels |
| 1996 | Bishop and Dilger formalize file TOCTTOU |
| 1997 | Mars Pathfinder priority inversion; Eraser lockset detector |
| 2002 | RCU merged into the Linux kernel |
| 2003 | Northeast blackout, with a race condition in XA/21 alarm software among its causes |
| 2004 | Java 5 ships the JSR-133 memory model |
| 2005 | Boehm's *Threads Cannot Be Implemented as a Library*; Borisov et al. filesystem mazes |
| 2007 | Amazon's Dynamo paper |
| 2008 | Boehm and Adve's C++ memory model paper; CHESS; Cahill et al.'s serializable snapshot isolation |
| 2009 | ThreadSanitizer v1 |
| 2010 | x86-TSO published in CACM |
| 2011 | C11 and C++11 standardize threads, atomics and data races; PostgreSQL 9.1 adds SSI |
| 2012 | Nasdaq Facebook IPO cross failure; TSan v2 in LLVM 3.2; Spanner paper |
| 2013 | Go race detector; TSan v2 in GCC 4.8; Bochspwn double fetches; Jepsen begins |
| 2015 | Starbucks gift-card race; Rust 1.0; *How Amazon Web Services Uses Formal Methods* |
| 2016 | Dirty COW; Kleppmann on distributed locking and fencing tokens |
| 2018 | GitHub split-brain outage; Linux Kernel Memory Model added to the kernel tree |
| 2019 | Docker `docker cp` symlink-exchange race |
| 2020 | KCSAN in Linux 5.8; `openat2()` in Linux 5.6; S3 strong consistency |
| 2023 | PortSwigger's single-packet attack; hazard pointers and RCU voted into C++26 |
| 2024 | regreSSHion (CVE-2024-6387) in OpenSSH |
| 2025 | AWS us-east-1 outage from a DNS automation race; runc container-escape races; C++26 deprecates `memory_order_consume` |

---

## 13. What history teaches

1. **Races are ancient and universal**: the same shape, two actors, shared state and an unexpected interleaving, appears in relay circuits, kernels, web shops and cloud control planes.
2. **The window is always bigger than you think**: skilled operators (Therac-25), order floods (Nasdaq), filesystem mazes, single-packet attacks and slow automation (AWS) all widened "impossible" windows.
3. **Intuition fails, so formalism wins**: every advance came from making ordering explicit, through semaphores, monitors, happens-before, memory models, isolation levels and fencing tokens.
4. **Fixes regress**: regreSSHion was a 2006 bug reintroduced in 2020, so concurrency invariants need tests and tools that keep guarding them.
5. **Tools changed the game**: ThreadSanitizer, KCSAN, Rust's type system, Jepsen and TLA+ turned races from folklore into things that can be detected, prevented or proved absent.
6. **Defense in depth matters**: in the blackout and the AWS outage a race was one link in a chain, and monitoring, safe defaults and human processes determined how far the damage spread.

---

## 14. References

- D. A. Huffman, *The Synthesis of Sequential Switching Circuits*, MIT Research Laboratory of Electronics Technical Report 274, 1954: <https://dspace.mit.edu/handle/1721.1/4804>
- T. J. Chaney and C. E. Molnar, *Anomalous Behavior of Synchronizer and Arbiter Circuits*, IEEE Transactions on Computers, 1973
- E. W. Dijkstra, *Over seinpalen* (EWD74): <https://www.cs.utexas.edu/~EWD/transcriptions/EWD00xx/EWD74.html>
- E. W. Dijkstra, *Cooperating Sequential Processes* (EWD123), 1965: <https://www.cs.utexas.edu/~EWD/transcriptions/EWD01xx/EWD123.html>
- E. W. Dijkstra, *Solution of a Problem in Concurrent Programming Control*, CACM 8(9), 1965
- E. G. Coffman, M. Elphick, A. Shoshani, *System Deadlocks*, ACM Computing Surveys, 1971
- L. Lamport, *Turing Lecture: The Computer Science of Concurrency: The Early Years*, CACM, 2015: <https://cacm.acm.org/research/turing-lecture-the-computer-science-of-concurrency>
- C. A. R. Hoare, *Monitors: An Operating System Structuring Concept*, CACM, 1974; *Communicating Sequential Processes*, CACM, 1978
- Erlang FAQ, *Academic and Historical Questions* (the origin of `!`): <https://www.erlang.org/faq/academic>
- L. Lamport, *A New Solution of Dijkstra's Concurrent Programming Problem* (bakery), CACM 1974; *Time, Clocks, and the Ordering of Events in a Distributed System*, CACM 1978; *How to Make a Multiprocessor Computer That Correctly Executes Multiprocess Programs*, IEEE TC 1979
- G. L. Peterson, *Myths About the Mutual Exclusion Problem*, Information Processing Letters, 1981
- W. S. McPhee, *Operating System Integrity in OS/VS2*, IBM Systems Journal 13(3), 1974
- M. Bishop and M. Dilger, *Checking for Race Conditions in File Accesses*, Computing Systems, 1996
- N. Leveson and C. Turner, *An Investigation of the Therac-25 Accidents*, IEEE Computer, 1993
- G. Reeves, *What really happened on Mars?* (Mars Pathfinder priority inversion account), 1997
- U.S.–Canada Power System Outage Task Force, *Final Report on the August 14, 2003 Blackout*, 2004: <https://www.energy.gov/sites/prod/files/oeprod/DocumentsandMedia/BlackoutFinal-Web.pdf>
- K. Poulsen, *Tracking the blackout bug*, SecurityFocus / The Register, April 2004: <https://www.theregister.com/2004/04/08/blackout_bug_report/>
- Nasdaq, *Post-Mortem for NASDAQ issues related to the Facebook Inc. (FB) IPO Cross*, May 21, 2012: <https://www.nasdaqtrader.com/TraderNews.aspx?id=ETA2012-20>
- U.S. SEC, Administrative Proceeding 34-69655 (Nasdaq, Facebook IPO), 2013: <https://www.sec.gov/files/litigation/admin/2013/34-69655.pdf>
- GitHub, *October 21 post-incident analysis*, 2018: <https://github.blog/2018-10-30-oct21-post-incident-analysis/>
- Amazon Web Services, *Summary of the Amazon DynamoDB Service Disruption in the Northern Virginia (US-EAST-1) Region*, October 2025: <https://aws.amazon.com/message/101925/>
- InfoQ, *Race Condition in DynamoDB DNS System: Analyzing the AWS US-EAST-1 Outage*, November 2025: <https://www.infoq.com/news/2025/11/aws-dynamodb-outage-postmortem>
- J. Manson, W. Pugh, S. Adve, *The Java Memory Model*, POPL 2005
- H.-J. Boehm, *Threads Cannot Be Implemented as a Library*, PLDI 2005
- H.-J. Boehm and S. Adve, *Foundations of the C++ Concurrency Memory Model*, PLDI 2008
- P. Sewell et al., *x86-TSO*, CACM 2010
- S. Savage et al., *Eraser: A Dynamic Data Race Detector for Multithreaded Programs*, ACM TOCS 1997
- K. Serebryany, T. Iskhodzhanov, *ThreadSanitizer: data race detection in practice*, WBIA 2009
- Chromium Blog, *Testing Chromium: ThreadSanitizer v2*, April 2014: <https://blog.chromium.org/2014/04/testing-chromium-threadsanitizer-v2.html>
- D. Vyukov and A. Gerrand, *Introducing the Go Race Detector*, Go Blog, 2013: <https://go.dev/blog/race-detector>
- C. Newcombe et al., *How Amazon Web Services Uses Formal Methods*, CACM, April 2015
- J. Gray et al., *Granularity of Locks and Degrees of Consistency in a Shared Data Base*, 1976
- H. Berenson et al., *A Critique of ANSI SQL Isolation Levels*, SIGMOD 1995
- M. Cahill, U. Röhm, A. Fekete, *Serializable Isolation for Snapshot Databases*, SIGMOD 2008
- M. Kleppmann, *How to do distributed locking*, 2016: <https://martin.kleppmann.com/2016/02/08/how-to-do-distributed-locking.html>
- M. Jurczyk and G. Coldwind, *Identifying and Exploiting Windows Kernel Race Conditions via Memory Access Patterns*, 2013: <https://j00ru.vexillium.org/papers/2013/bochspwn.pdf>
- E. Homakov, *Hacking Starbucks for unlimited coffee*, 2015: <https://sakurity.com/blog/2015/05/21/starbucks.html>
- J. Kettle, *Smashing the state machine: the true potential of web race conditions*, PortSwigger Research, 2023: <https://portswigger.net/research/smashing-the-state-machine>
- Qualys, *regreSSHion: RCE in OpenSSH's server, on glibc-based Linux systems (CVE-2024-6387)*, 2024: <https://www.qualys.com/2024/07/01/cve-2024-6387/regresshion.txt>
