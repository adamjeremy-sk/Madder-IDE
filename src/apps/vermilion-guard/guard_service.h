// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's service on the session bus: the IDEs it registers and the containers they open,
// their idle schedules, and every lock: at idle, at sleep and shutdown, at logout, when an IDE
// ends, and at the login check.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "apps/vermilion-guard/guard_ide.h"
#include "apps/vermilion-guard/login_sweep.h"
#include "apps/vermilion-guard/logind_sessions.h"
#include "apps/vermilion-guard/logind_watch.h"
#include "apps/vermilion-guard/xfce_screensaver.h"

typedef struct _GDBusConnection GDBusConnection;
typedef struct _GDBusMethodInvocation GDBusMethodInvocation;
typedef struct _GDBusNodeInfo GDBusNodeInfo;
typedef struct _GVariant GVariant;

namespace vermilion {

// The most IDEs registered at once, and from one process.
inline constexpr std::size_t kMostRegistrations = 8;
inline constexpr std::size_t kMostRegistrationsOfAProcess = 1;
// The most containers one registration may have open and waiting to be checked (R2-4).
inline constexpr std::size_t kMostContainersOfAnIde = 16;

// Whether the process `pid` may register beside the processes `registered` (one entry per
// registration): refused once kMostRegistrations are, or when `pid` has
// kMostRegistrationsOfAProcess already. The error reads "Refused the guard's call Register:
// REASON". Pure.
Status check_registration_room(const std::vector<pid_t>& registered, pid_t pid);

// The reason of the locks that logind's `operation` asks for.
LockReason sleep_reason(LogindOperation operation);

// A signal of `kind` for the registration `id`, its other fields as GuardSignal has them.
GuardSignal guard_signal(GuardSignalKind kind, const std::string& id);

// The real idle sources: X11IdleSource on the IDE's display, GnomeIdleSource on `session_bus`,
// WaylandIdleSource on the IDE's Wayland display with sockets named in `runtime_dir`.
IdleMaker real_idle_maker(GDBusConnection* session_bus, std::string runtime_dir);

// What the service runs on, all given, so that tests give private buses and fakes.
struct GuardServiceSetup {
    GDBusConnection* session_bus = nullptr; // the person's user bus: the guard's name and object
    GDBusConnection* system_bus = nullptr;  // logind's; null: no delay locks and no sessions
    uid_t uid = 0;                          // the person
    std::string user;                       // their name, as udisks' mount folders have it
    std::string runtime_dir;                // XDG_RUNTIME_DIR: the input store
    TraceFolders folders;   // the guard's own, for the login check with no IDE registered
    pid_t user_manager = 0; // the person's systemd user manager; 0 when not known
    LockTools tools;        // what finds and ends the drive's holders
    IdleMaker idle;         // the idle sources (real_idle_maker())
    GuardTimes times;
    // When this guard started, as the kernel counts it (field 22 of /proc/self/stat); 0: read
    // there.
    std::uint64_t start_time = 0;
    // The highest number an opening could have when this guard started (newest_opening_number()), 0
    // on a kernel that numbers no disks; none: read there.
    std::optional<std::uint64_t> newest_opening;
    // The system bus's connection has closed: no Prepare signal, session or screen lock reaches
    // the guard again, and the service cannot connect afresh. main ends the guard with a failure,
    // and systemd starts it again a second later (the IDEs register again within their grace).
    std::function<void()> system_bus_closed;
};

// The guard's service, on the main loop of the thread that starts it. start() exports the object
// kGuardObjectPath with kGuardInterface and queues for kGuardBusName (a second guard waits until
// the first leaves), and watches logind (delay locks, sessions) and the XFCE screensaver. Every
// call is checked: parse_guard_call(); Register only from the process it names (the bus's
// GetConnectionUnixProcessID of the caller), within check_registration_room(), with an executable
// that is a regular file, which is read off the main loop (ide_facts.h) and then closed; every
// other call on a registration only from the connection that registered it; ContainerOpened only
// once check_container_with_udisks() has passed, off the main loop, one check at a time for each
// registration (the next waits behind it, login_find_ms at most: an IDE that registers again sends
// all it has open at once), and at most kMostContainersOfAnIde open and waiting for each (more are
// refused at once), so that a peer that floods the call holds back nothing of the guard's (R2-4),
// and one opening for one registration: another's claim of it is refused while the first stands
// (S3c-6). A refusal is the D-Bus error kGuardRefusedError with the reason. Signals go to the
// registered IDE alone. A closed system bus is told through setup.system_bus_closed. Not copyable.
class GuardService {
public:
    GuardService(GuardServiceSetup setup, SecureLockServices services);
    ~GuardService();
    GuardService(const GuardService&) = delete;
    GuardService& operator=(const GuardService&) = delete;

    // Starts it, once. An error when the object cannot be exported.
    Status start();

    // For the tests: how many IDEs are registered, the digits of the containers they have open
    // that the guard checked, how many login checks have ended, how many ContainerOpened checks
    // are under way or waiting, and how many locks run (a lock's later cleanings included).
    std::size_t registrations() const { return ides_.size(); }
    std::vector<std::string> watched() const;
    int login_checks() const { return login_checks_; }
    std::size_t opening() const;
    std::size_t lock_jobs() const { return locks_.size(); }

private:
    struct Calls;
    struct LockJob {
        std::string ide;     // its registration, or empty when there is none
        LockRequest request; // its container and how to lock it, for every start (run_lock())
        std::unique_ptr<SecureLock> lock;
        std::string waits; // why it is not locked yet, as last told and logged; empty: it never was
        std::optional<std::string> told; // the words of the last Locked(true) sent
        std::string note_error;          // the last failure of its crash note that was logged
        // It locks nothing any more: Locked (its cleanings go on), or Failed and left to the IDE
        // that has the project open.
        bool over = false;
        // Sleep waits for it no longer (sleep_waits()): Locked, Failed or unmounted.
        bool settled = false;
        // A failed lock that no IDE has open is started again after unseen_retry_ms, and again,
        // until the drive is locked (R3-1).
        OneShot again;
    };
    // An unlocked container that nobody claims, first found at `since_us`, while an IDE is there
    // that may be opening it (R3-9).
    struct Suspect {
        GuardContainer container;
        std::int64_t since_us = 0; // monotonic
    };
    struct Opening { // a ContainerOpened to check
        GDBusMethodInvocation* invocation;
        GuardContainer container;
        // The sleep or shutdown that came while it waited: the project is locked once it is
        // checked, also when the delay lock has gone or the computer has woken up by then (R3-2).
        std::optional<LockReason> at_sleep;
        std::uint64_t key = 0; // its check's own, once that runs
        bool closed = false;   // the IDE has closed it since: it is not taken
        bool late = false;     // its check has run past login_find_ms: it holds the next no longer
    };

    // guard_service.cpp: the bus and the calls.
    void on_call(GDBusMethodInvocation* invocation, const char* method, GVariant* arguments);
    void on_register(GDBusMethodInvocation* invocation, GuardCall call);
    void registered(GDBusMethodInvocation* invocation, GuardCall call, pid_t caller);
    void on_opened(GDBusMethodInvocation* invocation, const std::string& id,
                   const GuardContainer& container);
    void check_opening(const std::string& id); // the next of opening_[id], once none runs
    // `number`: the opening's own (opening_number()), once `checked`.
    void opening_checked(const std::string& id, std::uint64_t key, const Status& checked,
                         std::uint64_t number);
    void container_checked(const Opening& opening, const std::string& id, const Status& checked);
    // Whether the person opened `container` in `ide` just now, which is input (R4-10), and the IDE
    // does not only repeat what it had open before this guard started.
    bool is_new_opening(const WatchedIde& ide, const GuardContainer& container) const;
    void closed(WatchedIde& ide, const std::string& digits);
    void unregister(const std::string& id);
    // The process of `ide`, which registers: the one its locks know already when it was here
    // before.
    std::shared_ptr<IdeProcess> process_of(const WatchedIde& ide) const;
    void emit(const WatchedIde& ide, const GuardSignal& signal);
    WatchedIde* find(const std::string& id);
    std::vector<std::string> ide_ids() const; // now, so that a loop survives a change of ides_

    // guard_service_watch.cpp: logind, the screensaver, the schedule's acts, the input store.
    void watch_desktop();
    void ask_session(const std::string& id, int times); // logind, for the session of the IDE `id`
    void session_known(const std::string& id, const LogindSession& session);
    void use_kept_input(WatchedIde& ide);
    void logged_out(const std::string& session);
    void locked_hint_changed(const std::string& session);
    bool screen_locked(const WatchedIde& ide) const;
    void act(WatchedIde& ide, const ScheduleAct& act);
    void count_down(WatchedIde& ide, int seconds);
    void note_input(const WatchedIde& ide, std::int64_t last_input_us);
    void store_inputs();
    SessionCore core() const;

    // guard_service_locks.cpp: the locks.
    void lock_ide(WatchedIde& ide, LockReason reason);
    void ask(WatchedIde& ide, LockReason reason, bool all); // LockNow (AskedLock)
    void start_locks(const std::string& id, bool answered);
    void start_lock(LockRequest request, const std::string& ide);
    void run_lock(std::uint64_t key); // the lock of the job `key` started (again)
    // Whether a lock runs, or waits for its next start, for this one opening.
    bool is_locking(const GuardContainer& container) const;
    // `ide` has opened `container`: the guard's older lock of it is given up, unless it has begun
    // to unmount the drive (DriveTurn). Then it goes on and is told to the IDE, LockNow first, so
    // that the IDE keeps the unsaved text (R4-8).
    void take_over(WatchedIde& ide, const GuardContainer& container);
    // Whether `ide` has the project that `job` locks open again, or is opening it (R3-4).
    bool has_again(const WatchedIde& ide, const LockJob& job) const;
    // Locked, to the job's IDE, or when it has none to every IDE there (R4-5); never to one that
    // has the project open again (R3-4). Whether any heard it.
    bool tell(const LockJob& job, bool locked, const std::string& message);
    void lock_reported(std::uint64_t key, const SecureLockReport& report);
    void ide_ended(const std::string& id, const std::optional<CrashRecord>& crash);
    void preparing(LogindOperation operation);
    // What may still be unlocked, or is not known yet, while the computer prepares to sleep or shut
    // down: a lock that has not unmounted its drive, a LockNow not answered, and, for
    // sleep_unknown_ms at most in all, an opening being checked and a login check due or out. The
    // one answer the delay lock goes by, worked out each time.
    bool sleep_waits() const;
    void settle_sleep(); // the delay lock goes once !sleep_waits(); asked after each change of it
    void sleep_over(LogindOperation operation);

    // guard_service_login.cpp: the login check.
    // `clean`: the listed projects' traces too, now or once the cleaning that is out has ended.
    void login_check(bool clean);
    void login_checked(const LoginSweepReport& report);
    void lock_unwatched(const GuardContainer& container);
    // A login check in `ms`, or sooner when one is due before or the computer prepares to sleep.
    void check_later(int ms);
    std::vector<GuardContainer> claimed_containers() const;

    GuardServiceSetup setup_;
    SecureLockServices services_;
    GDBusNodeInfo* node_ = nullptr;
    unsigned object_ = 0;
    unsigned name_ = 0;
    unsigned long system_closed_ = 0;                         // the system bus's "closed" handler
    std::map<std::string, std::unique_ptr<WatchedIde>> ides_; // by their registration id
    // The ContainerOpened checks of each registration id, one under way beside those that are late
    // (R3-8); they go on after the IDE has gone (a container checked then is locked).
    std::map<std::string, std::deque<Opening>> opening_;
    std::map<std::string, OneShot> check_bounds_; // when the one under way is late
    std::uint64_t next_check_ = 0;
    std::uint64_t next_id_ = 0;
    std::uint32_t next_serial_ = 0;
    std::map<std::uint64_t, LockJob> locks_; // by a key of their own
    std::uint64_t next_lock_ = 0;
    std::unique_ptr<LogindWatch> sleep_watch_;
    std::unique_ptr<LogindSessions> sessions_;
    std::unique_ptr<XfceScreenSaverWatch> screensaver_;
    std::map<std::string, std::unique_ptr<PidWatch>> leaders_; // by session id
    // Sleep or shutdown, from logind's Prepare signal until the wake or until it is called off.
    std::optional<LogindOperation> sleeping_;
    std::optional<LogindOperation> preparing_; // the same, until the guard's delay lock goes
    OneShot sleep_bound_; // running while it still waits for what is not known yet
    std::unique_ptr<LoginSweep> sweep_;
    std::int64_t sweep_started_us_ = 0; // monotonic
    bool sweep_again_ = false;
    std::vector<Suspect> suspects_; // the last login check's
    bool clean_due_ = false;        // the traces are to be cleaned by the next login check
    bool cleaning_out_ = false;     // a login check's cleaning has not ended
    int login_checks_ = 0;          // login checks ended
    OneShot login_grace_;
    OneShot check_timer_;           // the next login check that no session brings (check_later())
    std::int64_t check_due_us_ = 0; // when it comes, monotonic
    LastInputs inputs_;             // the store, as read at the start and kept since
    OneShot store_timer_;
    std::int64_t stored_us_ = 0; // when the store was last written
    std::shared_ptr<char> alive_ = std::make_shared<char>();
};

} // namespace vermilion
