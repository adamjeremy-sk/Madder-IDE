# Race Conditions

> **Race conditions guide** · **Index** · [Concurrency in code](concurrency-in-code.md) · [Security](security.md) · [Databases and distributed systems](databases-and-distributed-systems.md) · [History and incidents](history-and-incidents.md)

A race condition is a bug in which a program's correctness depends on the timing or order of events that it doesn't control, such as which thread runs first or which of two requests reaches a server first. This guide's four pages explain how races arise in threaded C and C++ code, how attackers turn them into exploits, and how they appear in databases and distributed systems. They also trace the history of races from the switching circuits of the 1950s to the cloud outages of 2025, and the output of every program and PostgreSQL session they show is real.

## The pages

| Page | Covers | Start here if you… |
|---|---|---|
| [**Concurrency in code**](concurrency-in-code.md) | Data races versus race conditions, atomicity, visibility and ordering, the common race shapes, mutexes and condition variables, atomics and the C/C++ memory model, lock-free pitfalls, deadlock and its relatives, signals, interrupts and `fork`, ThreadSanitizer and Clang Thread Safety Analysis | write or review multithreaded C or C++ and want to know what can go wrong and how to find it |
| [**Security**](security.md) | TOCTOU on files, content and authorization, double fetches, signal-handler and kernel races, limit overrun and the single-packet attack, ordering races in smart contracts, how attackers win races, defenses and a reviewer's checklist | write or review code that runs with more privilege than its callers, or a web application that enforces limits |
| [**Databases and distributed systems**](databases-and-distributed-systems.md) | Lost updates, isolation levels and their anomalies, uniqueness, idempotency keys, the transactional outbox, cache races, leases and fencing tokens, split brain, clocks, replication, queues and automation | build services on a database, a cache, a queue or more than one machine |
| [**History and incidents**](history-and-incidents.md) | Where the term came from, mutual exclusion from Dijkstra to Peterson, memory models, the tools era, the distributed turn, and failures from the Therac-25 to the 2025 AWS outage, with a timeline | want the background, or a documented incident to make the point to a team |

**Suggested reading order:** start with concurrency in code, since it sets out the vocabulary that the other pages build on, and go on to security or to databases and distributed systems as the work at hand requires. The history fits in whenever its questions arise, and each page defines its own terms and stands on its own.

## One shape, three settings

Every race in this guide needs the same three ingredients: concurrent actors, shared state and at least one writer. Nearly every one also has the same shape, in which an actor reads some state, decides something based on it and writes a result while another actor changes that state in between.

| Setting | The actors | The shared state | The usual fix |
|---|---|---|---|
| [Threads in one program](concurrency-in-code.md) | threads, signal and interrupt handlers, coroutines | memory, a file descriptor, a hardware register | one atomic operation, a lock held across check and act, a CAS loop |
| [Attacks](security.md) | an attacker's parallel requests, threads or swapped files | a path's binding, kernel memory, a balance or a coupon count | check and use in one atomic step: file descriptors, a conditional update, a single fetch |
| [Databases and distributed systems](databases-and-distributed-systems.md) | transactions, retried requests, replicas, automation jobs | a row, a cache key, a lease, a DNS record | a conditional update, a unique constraint, idempotency keys, fencing tokens checked by the resource |
