// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's watch of sleep and shutdown: logind's delay locks, one per operation, held until the
// guard has locked every project, and taken again once the operation is over.

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

typedef struct _GCancellable GCancellable;
typedef struct _GDBusConnection GDBusConnection;
typedef struct _GSource GSource;

namespace vermilion {

// logind's names on the system bus.
inline constexpr const char* kLogindBusName = "org.freedesktop.login1";
inline constexpr const char* kLogindPath = "/org/freedesktop/login1";
inline constexpr const char* kLogindManager = "org.freedesktop.login1.Manager";
inline constexpr const char* kLogindSession = "org.freedesktop.login1.Session";
inline constexpr const char* kLogindUser = "org.freedesktop.login1.User";

// How long one of the guard's calls to logind may take.
inline constexpr int kLogindCallMs = 5 * 1000;
// How long after a delay lock was refused, or not answered, it is asked for again.
inline constexpr int kLogindRetryMs = 5 * 1000;

// logind's error for an Inhibit while that operation is being prepared.
inline constexpr const char* kLogindInProgress = "org.freedesktop.login1.OperationInProgress";

// What the guard's delay locks tell logind (and `systemd-inhibit --list`).
inline constexpr const char* kInhibitWho = "Vermilion Editor";
inline constexpr const char* kInhibitWhy = "Locking encrypted projects";

// The operations logind holds off for the guard.
enum class LogindOperation { Sleep, Shutdown };

// The word logind's Inhibit takes for `operation`: "sleep" or "shutdown".
const char* logind_operation_word(LogindOperation operation);

// What the watch tells the guard, on the main loop. Each may be left empty.
struct LogindWatchEvents {
    // logind is about to suspend or hibernate (Sleep), or to power off or reboot (Shutdown): lock
    // every project at once, then release(operation). logind waits at most about 5 s for it.
    std::function<void(LogindOperation operation)> preparing;
    // A delay lock was refused, or logind did not answer: the guard still hears of the operation,
    // but logind will not wait for it until the lock is held again. Once for each run of failures
    // of one lock. `reason` is for the guard's log.
    std::function<void(LogindOperation operation, const std::string& reason)> not_held;
    // The operation is over: the computer woke up, or the operation was called off.
    std::function<void(LogindOperation operation)> over;
};

// The watch, on a connection to the system bus that it keeps a reference to, used from the main
// thread only; nothing in it waits. start() takes two delay locks, Inhibit("sleep", ...,
// "delay") and Inhibit("shutdown", ..., "delay"), never one of both: systemd 255 (Ubuntu 24.04)
// refuses "sleep:shutdown" to a user service with no session, as the guard is after a logout or at
// boot. It follows PrepareForSleep and PrepareForShutdown (never their WithMetadata twin, which
// comes too): at true, `preparing`; at false (after the wake, or an operation that was called
// off), `over`, and the lock of that operation is held again: the one still open if the guard has
// not released it (a lock stays valid from one operation to the next), else a new one. A lock that
// logind refused or did not answer (polkit still starting at boot, logind busy or restarting) is
// asked for again `retry_ms` later, and again until it is held (never while its operation is being
// prepared, when logind refuses it), and at once whenever logind's name gets an owner again. On
// 26.04 and later systemd-sleep freezes the guard's slice once the locks are gone, so nothing of
// the guard runs while the computer sleeps. Whenever logind's name has an owner (at the start, and
// when logind comes back) the watch reads PreparingForSleep and PreparingForShutdown: an operation
// already being prepared, which a guard started in its delay never heard of, is passed on at once
// (`preparing`), as is an Inhibit refused with kLogindInProgress; one that ended unheard takes its
// lock again. Each operation is passed on once however it is learned. Not copyable.
class LogindWatch {
public:
    // `system_bus` is the system bus, never null (main refuses to start without one), whose
    // closing its owner handles; the tests shorten `call_ms` and `retry_ms`.
    LogindWatch(GDBusConnection* system_bus, LogindWatchEvents events, int call_ms = kLogindCallMs,
                int retry_ms = kLogindRetryMs);
    ~LogindWatch();
    LogindWatch(const LogindWatch&) = delete;
    LogindWatch& operator=(const LogindWatch&) = delete;

    // Follows logind's signals and takes both delay locks.
    void start();
    // The guard has done what `operation` needs: its delay lock is closed, so logind goes on. It
    // does nothing unless logind is preparing that operation: outside one, the lock stays.
    void release(LogindOperation operation);
    // Whether the delay lock of `operation` is held now: never once the bus has closed, since no
    // Prepare signal can come then (the watch cannot connect afresh: its owner ends the guard).
    bool held(LogindOperation operation) const;

private:
    struct Link;
    struct Callbacks;
    friend struct Callbacks;

    // One operation's state.
    struct Lock {
        int fd = -1;
        bool taking = false;      // an Inhibit is out
        bool preparing = false;   // logind said true and not yet false
        bool told = false;        // not_held was called since the lock was last held
        GSource* retry = nullptr; // the next Inhibit after a failure
    };

    void take(LogindOperation operation);
    void taken(LogindOperation operation, int fd, const std::string& reason);
    void ask_preparing(LogindOperation operation);   // reads PreparingFor... (async)
    void refused_running(LogindOperation operation); // Inhibit refused: logind prepares it
    void prepare(LogindOperation operation, bool start);
    Lock& lock_of(LogindOperation operation);
    const Lock& lock_of(LogindOperation operation) const;

    GDBusConnection* bus_ = nullptr;
    LogindWatchEvents events_;
    int call_ms_ = kLogindCallMs;
    int retry_ms_ = kLogindRetryMs;
    GCancellable* cancellable_ = nullptr;
    unsigned name_watch_ = 0;    // logind's name: an owner again takes the locks not held
    std::shared_ptr<Link> link_; // the callbacks reach the watch through it; cut when it goes
    std::array<unsigned, 2> subscriptions_{};
    std::array<Lock, 2> locks_{}; // by LogindOperation
};

} // namespace vermilion
