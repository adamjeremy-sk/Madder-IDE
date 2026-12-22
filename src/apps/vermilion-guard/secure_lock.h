// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One container's lock as the guard's service drives it on its main loop: the steps of
// lock_steps.h run on worker threads, a lock that waits for holders it cannot end, and the two
// cleanings of the traces.

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "apps/vermilion-guard/lock_steps.h"
#include "apps/vermilion-guard/trace_cleaning.h"
#include "project/guard_settings.h"
#include "project/udisks_client.h"

typedef struct _GSource GSource;

namespace vermilion {

class SystemdUser;

// The times of a lock: parameters so that tests can shorten them; the defaults are the real ones.
struct SecureLockTimes {
    int lock_retry_ms = 1000; // a Lock found busy is tried once more after this
    int watch_ms = 1000;      // between two looks at the holders of a lock that waits
    // How often Lock is tried while no holder Vermilion can see is left but the drive stays busy
    // (each Lock that fails busy holds udisks about 5 s); also as soon as one of the person's
    // programs it cannot look into ends.
    int unseen_retry_ms = 30000;
    // The traces cleaned again after the lock: thumbnailers and the recently used files' writers
    // may write theirs while the first cleaning runs.
    int second_clean_ms = 10000;
    int gvfs_stop_wait_ms = kGvfsStopWaitMs;
    int rounds = 3; // looks at the holders, each followed by their ending, before the unmount
    // A step that has not answered by then, nor ended a program meanwhile (it hangs in the kernel:
    // a container on a network share that is gone), is told: Pending, kHeldSilent; its result is
    // still taken when it comes.
    int step_watch_ms = 20000;
};

// What a report is about.
enum class SecureLockStage {
    Pending, // not locked yet: `causes` says what holds it; told again when that changes
    Locked,  // the cleartext device has gone: nothing of the project can be read
    Failed,  // udisks refused the unmount or the Lock for another reason than a busy drive
    Cleaned, // a cleaning of the traces has ended: the first after the unmount, the second later
};

// Where a lock stands, told whole at each change.
struct SecureLockReport {
    SecureLockStage stage = SecureLockStage::Pending;
    bool locked = false; // the cleartext device has gone
    bool gone = false;   // Locked, but not by this lock: its opening was no longer there
    bool done = false;   // nothing more will be told: the lock may be destroyed
    unsigned causes = 0; // HeldBy flags while it waits
    std::string message; // for the IDE's Locked signal (guard_text()); empty when all went well
    std::vector<std::string> ended; // the programs ended, their names made fit (guard_text())
    int traces_removed = 0;         // thumbnails, gvfs files and recent items, both cleanings
    std::string note_error;         // why the crash note could not be written, for the log
};

// What a lock uses: udisks, and the person's user manager to stop gvfs's metadata daemon (null:
// it is not stopped).
struct SecureLockServices {
    UdisksClient udisks;
    std::shared_ptr<const SystemdUser> systemd;
};

// One container's lock (LockRequest), driven on the main loop of the thread that starts it, which
// it never holds: start_lock() on a worker; when the drive was unmounted (or was not mounted),
// lock_drive() on a worker, tried once more after lock_retry_ms when it is busy. A refusal of the
// start, or a Lock refused for another reason than a busy drive, is looked into (find_drive_now())
// and the start, or the Lock when the drive is unmounted, runs again watch_ms later, kLockStarts
// runs in all; when the person's own mount has gone by then and another account's is left, the lock
// waits for that one. When it was unmounted by force, or Lock stays busy, or the Lock of an
// unmounted drive is still refused after those runs (giving up would leave the drive unmounted and
// unlocked), the lock waits (Pending): it looks at the holders again every watch_ms (look_again(),
// ending those it may) and tries Lock only once none it can see is left, again after
// lock_retry_ms when that fails, then while the drive stays busy or refused every unseen_retry_ms
// or as soon as one of the programs it cannot look into ends. An IDE that may_be_ended() is
// ended once, by the start or by the first look that finds the drive still held with no program to
// end (S3b-4). Pending is told with its causes (a
// refused Lock with udisks' words), and again when they change. The traces are cleaned on a worker
// once the drive is unmounted (after the Lock when it was not forced, so that sleep is not held
// up), and again second_clean_ms after both the first cleaning and the lock are over. Destroying
// it gives the lock up: nothing more is told; a worker step under way finishes on what it holds.
// Not copyable.
// How many times a lock's start, or its Lock after a refusal, runs (R1f-5, R2-1), watch_ms apart,
// before a drive still mounted ends Failed (8b then keeps the container open and its idle schedule
// tries again later) and an unmounted one waits.
inline constexpr int kLockStarts = 3;

class SecureLock {
public:
    using Changed = std::function<void(const SecureLockReport& report)>;

    // A lock of `request`.
    SecureLock(LockRequest request, SecureLockServices services, LockTools tools,
               SecureLockTimes times = {});
    ~SecureLock();
    SecureLock(const SecureLock&) = delete;
    SecureLock& operator=(const SecureLock&) = delete;

    // Starts the lock, once. `changed` gets each report on the main loop, never from inside
    // start(); it may destroy this object.
    void start(Changed changed);

    // Sleep or shutdown has come while the lock runs (R2-6): from now on its steps go as at sleep
    // (is_hurried()): one round of endings with the sleep's grace, a busy Unmount straight to the
    // forced one, and only then the ending of an IDE that did not answer. Any thread may call it.
    void hurry() { *hurried_ = true; }

    // An IDE has opened the project: the lock ends no more programs and undoes nothing. Whether it
    // came in time (DriveTurn); then this lock is to be destroyed.
    bool give_up() { return turn_->give_up(); }

    const SecureLockReport& report() const { return report_; }

private:
    struct Job;

    void begin(); // the start's steps on a worker
    void started(const LockStart& start);
    void recheck(const std::string& reason); // after a refusal: what is there now
    void rechecked(const UdisksResult<DriveNow>& now);
    void try_lock();
    void tried(const LockAttempt& attempt);
    void wait_for_others_mounts(const DriveNow& now);
    void wait_unseen(); // Lock stays busy or refused: looks, and tries again now and then
    void look();
    void looked(const LookAgain& look);
    void clean();
    void cleaned(const TraceReport& traces);
    void lock_over(const std::string& message, bool gone = false); // Locked
    // Pending for `causes`, and the next look in `look_ms`, or after watch_ms.
    void wait_for(unsigned causes, std::optional<int> look_ms = std::nullopt);
    void after(int ms, void (SecureLock::*step)(), GSource*& timer);
    void tell(SecureLockStage stage);
    // `work` on the lock's pool, then `done` on the main loop while this lives, watched: the
    // lock is told silent() when the step has not answered after step_watch_ms (R2-7).
    void step(std::function<void()> work, std::function<void()> done);
    void silent();

    // For the next look: the drive was busy and the IDE was not ended yet, so that it may be the
    // one that holds it.
    bool is_held() const;

    std::shared_ptr<Job> job_; // shared with the workers' steps
    std::shared_ptr<std::atomic<bool>> hurried_ = std::make_shared<std::atomic<bool>>(false);
    bool ide_ended_ = false; // the IDE was ended, once: it is not tried again
    std::shared_ptr<DriveTurn> turn_ = std::make_shared<DriveTurn>();
    // When the step under way began or last ended programs, monotonic.
    std::shared_ptr<std::atomic<std::int64_t>> progress_us_ =
        std::make_shared<std::atomic<std::int64_t>>(0);
    std::shared_ptr<char> alive_ = std::make_shared<char>();
    Changed changed_;
    SecureLockReport report_;
    LockStart state_;              // the drive, its devices, holders and inner mounts
    std::string lock_message_;     // the Lock's or the failure's words
    std::string trace_message_;    // the cleaning's words
    bool lock_ended_ = false;      // Locked or Failed
    bool retried_ = false;         // the Lock after lock_retry_ms is the next one
    int starts_ = 0;               // the start's runs and the Lock's runs after a refusal
    std::string refusal_;          // the last refusal's words, for a Failed or a refused Lock
    bool unmounted_ = false;       // unmounted, until an answered look shows a mount point
    bool busy_ = false;            // the last Lock found the device in use
    bool refused_ = false;         // the last Lock, of an unmounted drive, was refused
    bool unseen_ = false;          // Lock found it busy with nothing it can see holding it
    int unseen_hidden_ = 0;        // the programs it could not look into at that Lock
    std::int64_t last_try_us_ = 0; // monotonic time of the last Lock
    int cleanings_ = 0;            // cleanings ended
    bool cleaning_ = false;        // a cleaning runs or is due
    GSource* timer_ = nullptr;     // the next look or Lock
    GSource* clean_timer_ = nullptr;
    GSource* watchdog_ = nullptr; // the step under way's
};

} // namespace vermilion
