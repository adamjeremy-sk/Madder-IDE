# Race Conditions: Databases and Distributed Systems

> **Race conditions guide** · [Index](index.md) · [Concurrency in code](concurrency-in-code.md) · [Security](security.md) · **Databases and distributed systems** · [History and incidents](history-and-incidents.md)

This page covers the races that happen between transactions, requests, processes and machines rather than between threads: lost updates, isolation levels and their anomalies, optimistic and pessimistic concurrency, retries and idempotency, caches, distributed locks and fencing tokens, leader election, clocks, replication, queues, automation, and how to test for all of them. It defines the terms it uses, and its code is in C++ and SQL.

> The SQL demonstrations were run against PostgreSQL 16.15 in two concurrent `psql` sessions driven by a script, and the outcomes and messages shown are the ones those sessions printed.

---

## Contents

1. [Races in 60 seconds](#1-races-in-60-seconds)
2. [Why distributed races are different](#2-why-distributed-races-are-different)
3. [The lost update](#3-the-lost-update)
4. [Isolation levels and their anomalies](#4-isolation-levels-and-their-anomalies)
5. [Check-then-insert and uniqueness](#5-check-then-insert-and-uniqueness)
6. [Optimistic concurrency across APIs](#6-optimistic-concurrency-across-apis)
7. [Duplicates, retries and idempotency](#7-duplicates-retries-and-idempotency)
8. [Dual writes and the outbox](#8-dual-writes-and-the-outbox)
9. [Cache races](#9-cache-races)
10. [Distributed locks, leases and fencing tokens](#10-distributed-locks-leases-and-fencing-tokens)
11. [Leader election and split brain](#11-leader-election-and-split-brain)
12. [Time and clocks](#12-time-and-clocks)
13. [Replication and eventual consistency](#13-replication-and-eventual-consistency)
14. [Queues and workflows](#14-queues-and-workflows)
15. [Control-plane and automation races](#15-control-plane-and-automation-races)
16. [Testing distributed races](#16-testing-distributed-races)
17. [Pattern cheat sheet](#17-pattern-cheat-sheet)
18. [Glossary](#18-glossary)
19. [References](#19-references)

---

## 1. Races in 60 seconds

A **race condition** exists when correctness depends on the timing or ordering of events that nobody controls. Inside one program the actors are threads, but in a distributed system they are requests, transactions, processes, replicas, data centers and automation jobs, and the shared state is a database row, a cache key, a file in object storage, a DNS record or a leader's identity.

The shape is always the same as in the in-memory version ([Concurrency in code](concurrency-in-code.md#31-atomicity-this-happens-all-at-once)): read some state, decide something based on it, write a result, while someone else changes the state in between.

---

## 2. Why distributed races are different

Distributed systems add problems that don't exist inside a single process:

- **No shared memory and no shared clock:** each node has its own view of the world, which is always slightly out of date.
- **Messages can be delayed, reordered, duplicated or lost**, so a request can arrive after a newer one, or arrive twice.
- **Partial failure:** a node can crash after doing the work but before replying, so the caller doesn't know whether the work happened.
- **Retries create concurrency:** a client that times out and retries is now racing its own earlier request.
- **Processes pause:** garbage collection, VM migration, swapping or a stopped container can freeze a process for seconds, after which it resumes believing that nothing changed.
- **Clocks drift and jump**, so wall-clock time isn't a reliable way to order events across machines ([Section 12](#12-time-and-clocks)).

The "fallacies of distributed computing" that L Peter Deutsch and his colleagues at Sun Microsystems listed, such as *the network is reliable*, *latency is zero* and *topology doesn't change*, name the assumptions that turn into race conditions when they fail.

---

## 3. The lost update

The most common database race is one in which two transactions each read a value, compute a new value in application code and write it back, so that the second write silently overwrites the first.

### Demonstration (PostgreSQL, default `READ COMMITTED`)

Starting from a balance of 100, session A withdraws 30 and session B withdraws 50, each by reading the balance, subtracting in the application and writing the result:

```sql
-- Session A                                -- Session B
BEGIN;                                      BEGIN;
SELECT balance FROM accounts WHERE id=1;    -- 100
                                            SELECT balance FROM accounts WHERE id=1;   -- 100
UPDATE accounts SET balance=70 WHERE id=1;
COMMIT;
                                            UPDATE accounts SET balance=50 WHERE id=1;
                                            COMMIT;
```

**Result: balance 50**, where it should be 20, because A's withdrawal was lost.

### Fix 1: let the database do the arithmetic, conditionally

```sql
UPDATE accounts
   SET balance = balance - 30
 WHERE id = 1 AND balance >= 30;     -- check the affected-row count: 1 = done, 0 = refused
```

With both sessions running this form, A subtracting 30 and B subtracting 50, the result was balance 20: B's `UPDATE` blocked on the row lock until A committed, then re-evaluated its `WHERE` clause against the new value and reported `UPDATE 1`. This is the simplest and most robust fix whenever the change can be written as one statement.

### Fix 2: pessimistic locking with `SELECT … FOR UPDATE`

```sql
BEGIN;
SELECT balance FROM accounts WHERE id = 1 FOR UPDATE;   -- locks the row until COMMIT
-- application logic decides the new value
UPDATE accounts SET balance = :new WHERE id = 1;
COMMIT;
```

With both sessions using `FOR UPDATE`, B's `SELECT` waited for A to commit and then read 70, and the final balance was 20. Use this form when the decision needs logic too complex for one statement, keep the transaction short, and lock rows in a consistent order to avoid deadlocks.

### Fix 3: optimistic concurrency with a version column

```sql
SELECT balance, version FROM accounts WHERE id = 1;      -- e.g. (100, 0)
UPDATE accounts
   SET balance = :new, version = version + 1
 WHERE id = 1 AND version = :version_read;               -- 0 rows => someone else won; retry
```

In the demonstration, A's update matched one row and B's matched 0 rows (`UPDATE 0`), because the version had moved on, so B knew to re-read and retry. Optimistic concurrency holds no locks while the application thinks, which makes it ideal across slow user interactions and APIs ([Section 6](#6-optimistic-concurrency-across-apis)), as long as conflicts are rare.

A C++ retry loop for the optimistic pattern adds jittered backoff, so that contending clients don't retry in lockstep:

```cpp
#include <chrono>
#include <random>
#include <thread>

// db.read() returns {balance, version}; db.update_if_version() returns rows affected.
template <class Db>
bool withdraw(Db& db, long id, long amount, int max_attempts = 8) {
    std::mt19937 rng{std::random_device{}()};
    for (int attempt = 0; attempt < max_attempts; ++attempt) {
        auto [balance, version] = db.read(id);
        if (balance < amount) return false;                       // business rule
        if (db.update_if_version(id, balance - amount, version) == 1)
            return true;                                          // we won
        // Lost the race: back off with "full jitter" before re-reading.
        auto cap = std::chrono::milliseconds(10) * (1 << attempt);
        std::uniform_int_distribution<long> d(0, cap.count());
        std::this_thread::sleep_for(std::chrono::milliseconds(d(rng)));
    }
    return false;                                                 // give up; report contention
}
```

---

## 4. Isolation levels and their anomalies

Databases offer **isolation levels** that trade performance for protection against specific races, called **anomalies**, and since Berenson and colleagues showed in 1995 (*A Critique of ANSI SQL Isolation Levels*) that the SQL standard's definitions were ambiguous and incomplete, real databases differ in what each level actually prevents.

### The anomalies

| Anomaly | What happens |
|---|---|
| **Dirty read** | reading another transaction's uncommitted changes |
| **Non-repeatable read / read skew** | reading the same data twice (or two related items) and seeing different committed states |
| **Phantom** | re-running a query and seeing new rows that another transaction inserted |
| **Lost update** | two read-modify-write cycles, one overwriting the other (Section 3) |
| **Write skew** | two transactions read overlapping data, each makes a decision based on it, and they update *different* rows, so together they break an invariant neither broke alone |

### Rough guide

| Anomaly | Read Committed | Repeatable Read | Snapshot Isolation | Serializable |
|---|---|---|---|---|
| Dirty read | prevented | prevented | prevented | prevented |
| Non-repeatable read | **possible** | prevented | prevented | prevented |
| Phantom | **possible** | **possible** (standard) | prevented for reads | prevented |
| Lost update | **possible** | depends on database | prevented (first updater wins) | prevented |
| Write skew | **possible** | **possible** | **possible** | prevented |

### What popular databases actually do

| Database | Default | Notes |
|---|---|---|
| **PostgreSQL** | Read Committed | `REPEATABLE READ` is snapshot isolation and refuses lost updates on the same row. `SERIALIZABLE` (since 9.1, 2011) is **serializable snapshot isolation**, which also catches write skew. |
| **MySQL / InnoDB** | Repeatable Read | plain `SELECT`s read a snapshot, but `UPDATE` and locking reads see the latest data, so application read-modify-write cycles can still lose updates |
| **Oracle** | Read Committed | its `SERIALIZABLE` level is snapshot isolation, so write skew is possible |
| **SQL Server** | Read Committed (locking) | optional `READ_COMMITTED_SNAPSHOT` and `SNAPSHOT` levels |

### Demonstration: PostgreSQL refusing a lost update under `REPEATABLE READ`

Run at `REPEATABLE READ` (`BEGIN ISOLATION LEVEL REPEATABLE READ;`), the read-then-write withdrawal from Section 3 failed at the second transaction's `UPDATE`, with SQLSTATE 40001:

```text
ERROR:  could not serialize access due to concurrent update
```

The balance stayed at 70, with only A's withdrawal applied, instead of silently becoming wrong, so the application must **catch SQLSTATE 40001 and retry the whole transaction.**

### Demonstration: write skew

In the classic example, a hospital requires at least one doctor on call, Alice and Bob are both on call, and both feel unwell at the same moment, so each transaction checks "are at least two doctors on call?", sees 2, and takes *its own* doctor off call:

```sql
-- Each session runs:
BEGIN ISOLATION LEVEL ...;
SELECT count(*) FROM doctors WHERE on_call;          -- both see 2
UPDATE doctors SET on_call = false WHERE name = :me; -- different rows!
COMMIT;
```

Run in both sessions concurrently, the two levels behaved differently:

```text
-- REPEATABLE READ: both COMMITs succeeded; doctors on call afterwards: 0
-- SERIALIZABLE: alice's COMMIT succeeded, and bob's COMMIT printed
ERROR:  could not serialize access due to read/write dependencies among transactions
DETAIL:  Reason code: Canceled on identification as a pivot, during commit attempt.
HINT:  The transaction might succeed if retried.
-- doctors on call afterwards: 1
```

Under snapshot isolation both transactions commit, because they wrote different rows, and the invariant is broken, leaving no doctor on call, while PostgreSQL's `SERIALIZABLE` detects the dangerous dependency and aborts one of the transactions with SQLSTATE 40001.

Write skew has four fixes:

- Use **`SERIALIZABLE`** isolation, with a retry on 40001.
- Lock the rows that the decision depends on with `SELECT … FROM doctors WHERE on_call FOR UPDATE`, after which, in the demonstration, the second session at `READ COMMITTED` waited and then saw only Bob still on call, and at `REPEATABLE READ` failed with 40001.
- **Materialize the conflict** by creating a row that every transaction affecting the invariant must update, such as a per-shift row, which turns write skew into an ordinary row conflict.
- Enforce the invariant with a constraint where possible, such as a unique index, an exclusion constraint or a `CHECK` constraint.

---

## 5. Check-then-insert and uniqueness

"Is the username free? If so, insert it" is a phantom-style race, in which two sessions both check, both see nothing, and both insert.

In the demonstration, both sessions' `SELECT` found no row for `sam`, and the first `INSERT` committed, while the second waited for that commit and then failed with SQLSTATE 23505 (`unique_violation`), because the table had a unique index:

```text
ERROR:  duplicate key value violates unique constraint "users_name_key"
DETAIL:  Key (name)=(sam) already exists.
```

**Let the database be the referee:**

```sql
CREATE UNIQUE INDEX users_name_key ON users (name);

-- Insert, and treat a unique violation (SQLSTATE 23505) as "already taken".
INSERT INTO users (name) VALUES ($1);

-- Or "insert if absent, otherwise do nothing / update":
INSERT INTO users (name, email) VALUES ($1, $2)
ON CONFLICT (name) DO NOTHING;                  -- PostgreSQL; MySQL: INSERT IGNORE / ON DUPLICATE KEY
```

Unique constraints hold however many sessions write at once, because the database checks them atomically with each insert or update, so use them for single-use tokens, one redemption per user, idempotency keys, "one active subscription per account" (a partial unique index) and deduplication.

---

## 6. Optimistic concurrency across APIs

When a user edits a document in a browser for five minutes, holding a database lock is impossible, so instead the server carries a version to the client and requires it back:

- **HTTP:** the server returns an `ETag` with the resource, the client sends `If-Match: "<etag>"` with its `PUT` or `PATCH`, and if the resource changed in the meantime the server responds 412 Precondition Failed (RFC 9110); servers can also demand conditional requests with 428 Precondition Required (RFC 6585).
- **Kubernetes:** every object has a `resourceVersion`, and an update carrying a stale version is rejected with 409 Conflict, after which controllers re-read and retry, which is why Kubernetes controllers are written as reconcile loops.
- **Object storage:** many stores support conditional writes ("only if the object's ETag matches" or "only if it doesn't exist"), which allow compare-and-swap on objects.

Without such a version, the classic "last save wins" bug silently discards one user's edits.

---

## 7. Duplicates, retries and idempotency

### Why duplicates are inevitable

If a client sends a request and the response is lost, the client can't tell whether the server did the work, so its only safe options are to give up or to retry, and retrying means that the same operation may execute twice: two charges, two emails, two orders. Message brokers make the same trade-off, since practical systems offer **at-least-once** delivery, which means duplicates.

"Exactly-once" delivery can't be guaranteed over an unreliable network, and what systems actually achieve is **effectively-once processing**: at-least-once delivery plus **idempotent** handling, so that applying an operation twice has the same effect as applying it once.

### Idempotency keys

In the scheme that payment APIs such as Stripe's popularized, the client generates a unique key per logical operation and sends it with every attempt, in an `Idempotency-Key` header that an IETF Internet-Draft is standardizing, and the server records the key with the result and replays the stored result for repeats:

```sql
CREATE TABLE idempotency (
    key          text PRIMARY KEY,           -- the unique constraint makes concurrent duplicates safe
    request_hash bytea NOT NULL,             -- reject reuse of a key with a different request
    status       text NOT NULL,              -- 'in_progress' | 'done'
    response     jsonb,
    created_at   timestamptz NOT NULL DEFAULT now()
);
```

Handling a request with key `K` takes three steps:

1. `INSERT INTO idempotency (key, request_hash, status) VALUES (K, H, 'in_progress')`, inside the same transaction as the business change if possible.
2. If the insert hits a unique violation, another attempt owns K, so return its stored response if it's `done`, or "in progress, retry later" if not (the IETF draft suggests 409 Conflict), and refuse the request if its hash differs.
3. Do the work and store the response, marking it `done`, in the same transaction as the business writes, so that you never record a response for work that didn't commit, or commit work without recording it.

In the demonstration, a second session that inserted the same key while the first held it waited for the first to commit and then failed with SQLSTATE 23505 on `idempotency_pkey`.

### Natural idempotency

Prefer operations that are idempotent by design: "set status to shipped" rather than "advance status", "add item with client-generated ID X" rather than "add an item", and a `PUT` of a full resource rather than an incremental `POST`.

---

## 8. Dual writes and the outbox

A common race arises when a service updates its database and publishes an event, or updates a search index or a cache, as two separate steps:

- If the service crashes in between, the two systems disagree permanently.
- If two requests run concurrently, their writes can reach the database in one order and the broker or index in the other, leaving the index showing the *older* value.

In the **transactional outbox pattern**, the service writes the event into an `outbox` table in the same database transaction as the state change, and a separate relay, either a poller or change-data-capture with a tool such as Debezium, reads the outbox in commit order and publishes it. Consumers must still be idempotent, because the relay can publish an event twice, but downstream systems receive events in the order in which the database committed them, which removes the ordering race.

---

## 9. Cache races

### Stale set after invalidate (cache-aside)

```text
Reader                              Writer
cache miss for key K
read K from DB  -> old value
                                    update K in DB -> new value
                                    delete K from cache
set cache K = old value             (stale value now cached indefinitely)
```

Four fixes address this race:

- **Leases or tokens:** Facebook's memcache paper (NSDI 2013) describes giving a reader a lease token on a miss, and a set is accepted only if no invalidation has happened since the lease was issued.
- **Versioned values:** store the row version with the cached value, and never overwrite a newer version with an older one (compare-and-set on the cache).
- **Short TTLs** are a backstop, so that staleness stays bounded even when everything else fails.
- **Write-through from the change stream** updates or invalidates caches from the database's ordered change log rather than from application code.

### Cache stampede (thundering herd)

When a popular key expires, thousands of requests can miss simultaneously and all hit the database. The fixes are **request coalescing**, which allows one fetch per key while other requests wait for its result, leases that let only one client refill the key, serving the stale value while one request refreshes it, and **probabilistic early expiration** (Vattani and colleagues, VLDB 2015), in which each request refreshes slightly early with a probability that rises as expiry approaches.

---

## 10. Distributed locks, leases and fencing tokens

### Why a lock with a timeout isn't enough

Distributed locks usually come with a **lease**, under which the holder owns the lock for, say, 10 seconds, so that a crashed holder doesn't block everyone forever (Gray and Cheriton described leases in 1989), and the flaw is that **a process can't know that it still holds a lease**:

```text
Client 1 acquires lock (lease 10 s)
Client 1 pauses (GC, VM migration, swapping) for 15 s
            lease expires; Client 2 acquires lock and writes to storage
Client 1 resumes, still believes it holds the lock, and writes to storage
=> two "exclusive" writers; data corrupted
```

Checking the lease just before writing doesn't help, because the pause can happen between the check and the write, which makes it a TOCTOU race across machines.

### Fencing tokens

Martin Kleppmann's 2016 essay *How to do distributed locking* popularized the fix, in which the lock service hands out a monotonically increasing token with each grant and **the storage system rejects any write carrying a token lower than one it has already seen**:

```cpp
#include <cstdint>
#include <mutex>
#include <stdexcept>
#include <string>

// Storage side: the resource itself enforces exclusivity, so stale lock holders are harmless.
class FencedStore {
    std::mutex m_;
    std::uint64_t highest_token_ = 0;
    std::string value_;
public:
    void write(std::uint64_t token, std::string v) {
        std::lock_guard g(m_);
        if (token < highest_token_)
            throw std::runtime_error("stale fencing token: lock was lost");
        highest_token_ = token;
        value_ = std::move(v);
    }
};
// Client 1 got token 33, paused; client 2 got token 34 and wrote.
// When client 1 wakes and writes with token 33, the store refuses.
```

Three lessons follow:

- Use a lock service built on **consensus** (ZooKeeper, etcd, Consul) when correctness matters, since its revision numbers, such as ZooKeeper's `zxid` and etcd's revision, work as fencing tokens.
- Kleppmann argued that algorithms such as Redis's Redlock, which depend on timing assumptions, can't provide this safety, and Redis's author published a rebuttal, but whichever side is right about Redlock, the principle holds that the resource must check, not just the client.
- If a lock exists only for efficiency, to avoid duplicate work, occasional double execution may be acceptable, but if it exists for correctness, it needs fencing.

---

## 11. Leader election and split brain

Many systems elect a single leader to serialize writes, and if the old leader is merely slow or partitioned rather than dead when a new leader is elected, two nodes may both act as leader, which is called **split brain**:

- **Quorums:** require a majority to elect a leader or commit a write, since two disjoint majorities can't exist.
- **Epochs, terms and ballots:** Raft's *terms* and Paxos's *ballot numbers* give each leadership period a number, and messages from an older term are ignored, which is fencing again.
- **STONITH** ("shoot the other node in the head"): in clusters with shared storage, forcibly power off or isolate the old leader before the new one starts.
- **Be careful with automated failover:** in October 2018, a 43-second network partition led GitHub's database failover tooling to promote replicas in another data center, writes landed on both sides, and reconciling them left the site degraded for about a day ([History and incidents](history-and-incidents.md#github-2018)).

---

## 12. Time and clocks

### Wall clocks lie

- Clocks on different machines drift apart, and NTP corrections can make a clock jump backwards or forwards.
- **Leap seconds** have caused real outages: on January 1, 2017, Cloudflare's DNS service failed in places when a leap second made a computed time difference negative, which the code had assumed impossible.
- Virtual machines can be paused and resumed with stale clocks.

The consequences reach both data and timing:

- **Last-write-wins by timestamp** silently discards data when a node's clock is behind, since a write that really happened later can carry an earlier timestamp.
- **Timeouts and leases measured with wall-clock time** can expire instantly or never.

### Rules

1. Measure durations and timeouts with a **monotonic clock** (`std::chrono::steady_clock`, `CLOCK_MONOTONIC`), never with `system_clock`:

    ```cpp
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) { /* ... */ }  // immune to clock jumps
    ```

2. Order events with **logical clocks**, not wall time:
   - **Lamport clocks** (1978) give a total order consistent with causality.
   - **Vector clocks** detect whether two updates are causally ordered or concurrent, in which case they conflict.
   - **Hybrid logical clocks** (Kulkarni and colleagues, 2014) combine physical time with a logical counter, staying close to wall time while preserving causality.
3. If you need global ordering by real time, bound the uncertainty explicitly, as Google Spanner's **TrueTime** does with GPS and atomic clocks, waiting out the uncertainty before committing.

---

## 13. Replication and eventual consistency

When reads can go to replicas that lag behind the primary, new races appear:

- **Read-your-writes violation:** a user updates their profile, the next page load reads from a lagging replica, and the change appears to have vanished.
- **Monotonic-reads violation:** successive reads hit different replicas, and data appears to go backwards in time.
- **Causality violation:** a reply becomes visible before the message it replies to.

Terry and colleagues' 1994 **session guarantees** (read your writes, monotonic reads, writes follow reads, monotonic writes) name what applications usually need, and the common techniques are to read from the primary for a short time after a write, to route a user's session to one replica, or to track the last write position and wait until the replica has caught up.

For data that must accept concurrent writes in several places, as in offline-first apps and multi-region active-active systems, **CRDTs** (conflict-free replicated data types; Shapiro and colleagues, 2011) are data structures whose merge operation always converges, regardless of order.

Cloud services have moved toward stronger defaults, and Amazon S3, for one, switched from eventual to **strong read-after-write consistency** in December 2020, removing a long-standing class of application races.

---

## 14. Queues and workflows

- **Duplicates:** at-least-once queues redeliver messages whose processing wasn't acknowledged in time, so with Amazon SQS, if processing takes longer than the visibility timeout, another consumer receives the same message while the first is still working; make consumers idempotent, and record processed message IDs under a unique constraint.
- **Ordering:** Kafka preserves order only within a partition, so messages for the same entity must share a partition key and a single entity should have one consumer at a time, and multiple consumer threads can still reorder processing unless work is serialized per key.
- **Out-of-order events:** an "updated" event can arrive before "created", or an older update after a newer one, so include a version or sequence number and ignore anything older than what has already been applied.
- **Long workflows:** multi-step business processes across services (order → payment → shipment) can't use one ACID transaction, so **sagas** run each step with a compensating action and workflow engines persist state between steps, and each step must be idempotent while the workflow copes with steps completing in unexpected orders.

---

## 15. Control-plane and automation races

Infrastructure automation, such as DNS managers, configuration pushers, autoscalers and Kubernetes controllers, is a distributed system acting on shared state, and it races like any other.

### Case study: AWS us-east-1, October 2025

AWS's post-event summary traced a regional disruption of roughly 15 hours to a **latent race condition** in the automation that manages DNS records for DynamoDB ([History and incidents](history-and-incidents.md#aws-us-east-1-2025)). Independent "enactor" processes applied DNS plans, and one fell far behind and applied an older plan over a newer one, while almost simultaneously another enactor's cleanup step deleted the plans it considered stale, including the one now in effect. The regional endpoint was left with an empty DNS record that the automation couldn't repair on its own, and AWS disabled the automation worldwide while it added safeguards.

The underlying pattern is common, since **two actors each make a correct decision on their own snapshot of the world, and together they produce an impossible state**, and the defenses start with a generation check:

```cpp
#include <atomic>
#include <cstdint>

// Apply a plan only if it's newer than what's in effect: a generation check (compare-and-swap).
struct Plan { std::uint64_t generation; /* ... records ... */ };

class Applier {
    std::atomic<std::uint64_t> applied_generation_{0};
public:
    bool try_apply(const Plan& p) {
        std::uint64_t cur = applied_generation_.load();
        do {
            if (p.generation <= cur) return false;        // stale plan: refuse
        } while (!applied_generation_.compare_exchange_weak(cur, p.generation));
        // In a real system the generation check and the write must be one atomic
        // operation on the shared store itself (a conditional write), not in local memory.
        return true;
    }
};
```

- **Monotonic generations:** refuse to apply anything older than what's in effect, enforced by the store with a conditional write.
- **Never delete what's in use:** cleanup must verify, atomically, that a resource isn't currently active.
- **Safety invariants checked before commit**, such as "never publish an empty record set".
- **Rate limits and blast-radius limits** on automation, so that a bad decision can't propagate everywhere at once.
- **Reconcile loops with optimistic concurrency**, as in the Kubernetes model, which reads, computes, writes conditionally and retries on conflict.

---

## 16. Testing distributed races

| Technique | What it does |
|---|---|
| **Concurrent integration tests** | run the same operation from many threads or connections at once, as the demonstrations in this guide did |
| **Jepsen** (Kyle Kingsbury, since 2013) | runs real databases under network partitions, clock skew and crashes, then checks histories for lost writes and isolation violations. Its checkers (Knossos, Elle) analyze consistency. |
| **Linearizability checkers** (Knossos, Porcupine) | check whether a recorded history of operations could have happened on a single correct copy |
| **Deterministic simulation testing** | runs the entire system in a single-threaded simulator with controlled time, network and failures, so any failure can be replayed exactly. FoundationDB is the best-known example. |
| **TLA+ / P / model checking** | verify the design of a protocol (locking, leader election, failover) by exploring all interleavings. AWS has described finding subtle bugs in this way (Newcombe et al., CACM 2015). |
| **Chaos engineering** | inject real failures (kill nodes, add latency, partition networks) in staging or production, as Netflix popularized with Chaos Monkey |
| **Fault injection in clients** | drop responses after the server commits, to make sure retries are idempotent |

---

## 17. Pattern cheat sheet

| Problem | Pattern |
|---|---|
| Read-modify-write on a row | single conditional `UPDATE … SET x = x - :d WHERE … AND x >= :d` |
| Complex decision on current data | `SELECT … FOR UPDATE` in a short transaction, or `SERIALIZABLE` + retry |
| User edits over time | version column / ETag + `If-Match`, reject stale writes |
| Invariant spanning several rows | `SERIALIZABLE`, explicit locks, or materialize the conflict into one row |
| "Insert if not exists" | unique constraint + `INSERT … ON CONFLICT` |
| Retries and duplicate requests | idempotency keys under a unique constraint, natural idempotency |
| DB write + event publish | transactional outbox, ordered relay, idempotent consumers |
| Cache staleness | leases/versions, invalidate from the change log, TTL backstop |
| Cache stampede | request coalescing, stale-while-revalidate, probabilistic early refresh |
| Exclusive access across machines | consensus-based lock service + **fencing tokens checked by the resource** |
| Leader election | quorums + terms/epochs, fence the old leader |
| Timeouts | monotonic clocks |
| Ordering events | logical / vector / hybrid logical clocks, sequence numbers, not wall time |
| Replica lag | read-your-writes routing, session guarantees |
| Queue duplicates and reordering | idempotent consumers, per-key partitioning, version checks |
| Automation acting on shared state | generation checks enforced by the store, "never delete active" invariants, blast-radius limits |
| `40001` serialization failures | catch and retry the **whole** transaction, with jittered backoff |

---

## 18. Glossary

- **Lost update:** one read-modify-write cycle overwriting the result of another that ran concurrently.
- **Isolation level:** the degree to which a database protects concurrent transactions from each other's effects.
- **Snapshot isolation:** an isolation level in which each transaction reads a consistent snapshot, which prevents most anomalies but allows write skew.
- **Serializable:** the guarantee that the outcome equals some one-at-a-time execution of the same transactions.
- **SSI (serializable snapshot isolation):** snapshot isolation plus the detection of dangerous dependency patterns, as in PostgreSQL's `SERIALIZABLE`.
- **Write skew:** concurrent transactions that each preserve an invariant on their own but violate it together by updating different rows.
- **Phantom:** a row that appears in a repeated query because another transaction inserted it concurrently.
- **Pessimistic / optimistic concurrency control:** locking first and then acting, versus acting and then checking for conflicts at commit or write time.
- **Idempotent:** describes an operation that has the same effect when applied more than once as when applied once.
- **At-least-once / effectively-once:** delivery that may duplicate messages, versus processing that tolerates the duplicates.
- **Transactional outbox:** a table that stores outgoing events in the same transaction as the state change that produced them.
- **Lease:** a time-limited grant, such as a lock that expires unless its holder renews it.
- **Fencing token:** a monotonically increasing number that lets a resource reject writes from stale lock holders.
- **Split brain:** a state in which two nodes both believe that they are the leader.
- **Quorum:** a majority, or another intersecting subset, of the nodes that must agree for a decision to stand.
- **Monotonic clock:** a clock that never goes backwards, used for measuring durations and timeouts.
- **Logical / vector / hybrid logical clock:** counters that order events by causality rather than by wall time.
- **CRDT:** a replicated data type whose merges always converge to the same state, regardless of order.
- **Saga:** a multi-step workflow in which each step has a compensating action that undoes it.

---

## 19. References

- H. Berenson, P. Bernstein, J. Gray, J. Melton, E. O'Neil, P. O'Neil, *A Critique of ANSI SQL Isolation Levels*, SIGMOD 1995
- M. Cahill, U. Röhm, A. Fekete, *Serializable Isolation for Snapshot Databases*, SIGMOD 2008; D. Ports and K. Grittner, *Serializable Snapshot Isolation in PostgreSQL*, VLDB 2012
- PostgreSQL documentation, *Transaction Isolation*: <https://www.postgresql.org/docs/current/transaction-iso.html>
- M. Kleppmann, *Designing Data-Intensive Applications*, O'Reilly, 2017 (chapters on transactions and the trouble with distributed systems)
- M. Kleppmann, *How to do distributed locking*, 2016: <https://martin.kleppmann.com/2016/02/08/how-to-do-distributed-locking.html>; S. Sanfilippo, *Is Redlock safe?*, 2016: <http://antirez.com/news/101>
- C. Gray and D. Cheriton, *Leases: An Efficient Fault-Tolerant Mechanism for Distributed File Cache Consistency*, SOSP 1989
- R. Nishtala et al., *Scaling Memcache at Facebook*, NSDI 2013
- A. Vattani, F. Chierichetti, K. Lowenstein, *Optimal Probabilistic Cache Stampede Prevention*, VLDB 2015
- L. Lamport, *Time, Clocks, and the Ordering of Events in a Distributed System*, CACM 1978
- S. Kulkarni et al., *Logical Physical Clocks and Consistent Snapshots in Globally Distributed Databases*, 2014
- J. Corbett et al., *Spanner: Google's Globally-Distributed Database*, OSDI 2012
- D. Terry et al., *Session Guarantees for Weakly Consistent Replicated Data*, PDIS 1994
- M. Shapiro et al., *Conflict-free Replicated Data Types*, SSS 2011
- D. Ongaro and J. Ousterhout, *In Search of an Understandable Consensus Algorithm (Raft)*, USENIX ATC 2014
- RFC 9110, *HTTP Semantics* (conditional requests, 412); RFC 6585 (428 Precondition Required)
- IETF HTTPAPI working group, *The Idempotency-Key HTTP Header Field* (Internet-Draft): <https://datatracker.ietf.org/doc/draft-ietf-httpapi-idempotency-key-header/>
- B. Leach, *Implementing Stripe-like Idempotency Keys in Postgres*, 2017: <https://brandur.org/idempotency-keys>
- Wikipedia, *Fallacies of distributed computing*: <https://en.wikipedia.org/wiki/Fallacies_of_distributed_computing>
- Cloudflare, *How and why the leap second affected Cloudflare DNS*, January 2017: <https://blog.cloudflare.com/how-and-why-the-leap-second-affected-cloudflare-dns/>
- GitHub, *October 21 post-incident analysis*, 2018: <https://github.blog/2018-10-30-oct21-post-incident-analysis/>
- Amazon Web Services, *Summary of the Amazon DynamoDB Service Disruption in the Northern Virginia (US-EAST-1) Region*, October 2025: <https://aws.amazon.com/message/101925/>
- InfoQ, *Race Condition in DynamoDB DNS System: Analyzing the AWS US-EAST-1 Outage*, November 2025: <https://www.infoq.com/news/2025/11/aws-dynamodb-outage-postmortem>
- Amazon Web Services, *Amazon S3 now delivers strong read-after-write consistency*, December 2020
- K. Kingsbury, Jepsen analyses: <https://jepsen.io/analyses>; K. Kingsbury and P. Alvaro, *Elle: Inferring Isolation Anomalies from Experimental Observations*, VLDB 2021
- C. Newcombe et al., *How Amazon Web Services Uses Formal Methods*, CACM, April 2015
