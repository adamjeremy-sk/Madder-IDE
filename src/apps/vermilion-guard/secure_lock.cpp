// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lock's course on the main loop: each step started on a worker and its result taken back,
// the waiting for holders, the two cleanings, and the reports.

#include "apps/vermilion-guard/secure_lock.h"

#include <glib.h>

#include <algorithm>
#include <utility>

#include "apps/vermilion-guard/trace_prefixes.h"
#include "apps/vermilion-guard/worker_task.h"

namespace vermilion {

// What the workers' steps use. The main thread changes nothing in it after start().
struct SecureLock::Job {
    LockRequest request;
    SecureLockServices services;
    LockTools tools;
    SecureLockTimes times;
};

namespace {

// The cleaning of the drive's traces: the URI prefixes of every place it was mounted, and its
// file system's UUIDs.
TraceWork trace_work(const LockRequest& request, const DriveNow& drive) {
    TraceWork work{request.folders, {}, drive.fs_uuids};
    std::vector<std::string> points = drive.mount_points;
    points.push_back(request.container.mount);
    // Where udisks mounts it, also when it shows no mount point now (unmounted before).
    for (const std::string& point :
         drive_mount_points(g_get_user_name(), request.container.digits)) {
        points.push_back(point);
    }
    for (const std::string& point : points) {
        const std::string prefix = drive_uri_prefix(point);
        if (!prefix.empty() &&
            std::find(work.prefixes.begin(), work.prefixes.end(), prefix) == work.prefixes.end()) {
            work.prefixes.push_back(prefix);
        }
    }
    const std::string& registered = request.container.fs_uuid; // the drive may show none now
    if (!registered.empty() &&
        std::find(work.fs_uuids.begin(), work.fs_uuids.end(), registered) == work.fs_uuids.end()) {
        work.fs_uuids.push_back(registered);
    }
    return work;
}

bool is_mounted_as_registered(const DriveNow& now, const GuardContainer& container) {
    return std::find(now.mount_points.begin(), now.mount_points.end(), container.mount) !=
           now.mount_points.end();
}

constexpr const char* kLockFailedWords = "Could not lock the encrypted project: ";

// The words of a failure for `reason`, which may have them already (a refused Lock's).
std::string failure_words(const std::string& reason) {
    return reason.rfind(kLockFailedWords, 0) == 0 ? reason : kLockFailedWords + reason;
}

void drop(GSource*& source) {
    if (source != nullptr) {
        g_source_destroy(source);
        g_source_unref(source);
        source = nullptr;
    }
}

} // namespace

SecureLock::SecureLock(LockRequest request, SecureLockServices services, LockTools tools,
                       SecureLockTimes times)
    : job_(std::make_shared<Job>(
          Job{std::move(request), std::move(services), std::move(tools), times})) {
    job_->request.hurried = hurried_;
    job_->request.turn = turn_;
    // Each ending, which may take its whole grace, is a sign of life for the watchdog (R3-10).
    job_->tools.end_users = [end = job_->tools.end_users, at = progress_us_](
                                const std::vector<DriveUser>& to_end, int grace_ms) {
        const EndReport report = end(to_end, grace_ms);
        *at = g_get_monotonic_time();
        return report;
    };
    // So is a scan that ended, which has a time of its own.
    job_->tools.find_users = [find = job_->tools.find_users,
                              at = progress_us_](const std::vector<dev_t>& devices, bool hurried) {
        Result<DriveUsers> found = find(devices, hurried);
        *at = g_get_monotonic_time();
        return found;
    };
    job_->tools.end_ide = [end = job_->tools.end_ide, at = progress_us_](int pidfd, int grace_ms) {
        const bool ended = end(pidfd, grace_ms);
        *at = g_get_monotonic_time();
        return ended;
    };
}

SecureLock::~SecureLock() {
    drop(timer_);
    drop(clean_timer_);
    drop(watchdog_);
}

void SecureLock::start(Changed changed) {
    changed_ = std::move(changed);
    starts_ = 1;
    begin();
}

void SecureLock::step(std::function<void()> work, std::function<void()> done) {
    *progress_us_ = g_get_monotonic_time();
    after(job_->times.step_watch_ms, &SecureLock::silent, watchdog_);
    const std::weak_ptr<char> alive = alive_;
    run_on_lock_worker(std::move(work), [this, alive, done = std::move(done)] {
        if (alive.lock()) {
            drop(watchdog_);
            done();
        }
    });
}

void SecureLock::silent() {
    if (lock_ended_ || (report_.causes & kHeldSilent) != 0) {
        return; // told already; the step's result is still taken when it comes
    }
    const std::int64_t quiet_ms = (g_get_monotonic_time() - *progress_us_) / 1000;
    if (quiet_ms < job_->times.step_watch_ms) { // it has ended programs since: it goes on
        return after(job_->times.step_watch_ms - static_cast<int>(quiet_ms), &SecureLock::silent,
                     watchdog_);
    }
    report_.causes |= kHeldSilent;
    tell(SecureLockStage::Pending);
}

void SecureLock::begin() {
    const std::shared_ptr<Job> job = job_;
    const auto result = std::make_shared<LockStart>();
    step(
        [job, result] {
            *result = start_lock(job->request, job->services.udisks, job->tools, job->times.rounds);
        },
        [this, result] { started(*result); });
}

void SecureLock::started(const LockStart& start) {
    state_ = start;
    unmounted_ = unmounted_ || !start.failure;
    ide_ended_ = ide_ended_ || start.ide_ended;
    report_.note_error = start.note_error;
    for (const ProgramName& program : start.holders.ended) {
        report_.ended.push_back(guard_text(program.comm));
    }
    if (start.failure) {
        return recheck(start.failure->reason);
    }
    if (start.forced) {
        clean();
        return look();
    }
    try_lock();
}

void SecureLock::recheck(const std::string& reason) {
    refusal_ = reason;
    const std::shared_ptr<Job> job = job_;
    const auto result = std::make_shared<UdisksResult<DriveNow>>(DriveNow{});
    step(
        [job, result] {
            *result = find_drive_now(job->services.udisks, job->request.container,
                                     job->tools.opening_number);
        },
        [this, result] { rechecked(*result); });
}

void SecureLock::rechecked(const UdisksResult<DriveNow>& now) {
    if (now && (now.value().loop.empty() || now.value().cleartext.empty())) {
        return lock_over("", true); // locked meanwhile (an eject, another lock)
    }
    if (now) { // only a look that was answered changes what is known (R3-1)
        unmounted_ = now.value().mount_points.empty();
        state_.drive = unmounted_ ? now.value() : state_.drive;
        const dev_t device = now.value().device; // its holders are looked for by it (R3-11)
        if (std::find(state_.devices.begin(), state_.devices.end(), device) ==
            state_.devices.end()) {
            state_.devices.push_back(device);
        }
        if (!unmounted_ && !is_mounted_as_registered(now.value(), job_->request.container)) {
            return wait_for_others_mounts(now.value());
        }
    }
    if (starts_ < kLockStarts) { // each run waits and counts: unmounted, the Lock; else the start
        ++starts_;
        if (!unmounted_) {
            turn_->give_back();
        }
        return after(job_->times.watch_ms, unmounted_ ? &SecureLock::try_lock : &SecureLock::begin,
                     timer_);
    }
    if (unmounted_) { // giving up would leave it unmounted and unlocked: told, tried again
        refused_ = true;
        return wait_unseen();
    }
    turn_->give_back();
    lock_message_ = failure_words(refusal_);
    lock_ended_ = true;
    report_.done = true; // still mounted: there is nothing to clean
    tell(SecureLockStage::Failed);
}

// The person's own mount of the drive has gone, and udisks refuses to undo what is left: another
// account's (root's bind of it, S3b-3). It is waited for as a mount inside the drive that cannot be
// undone, never taken as a failure for lack of a session. While the person's own mount stands, a
// refusal (polkit away) is no such case: the starts go on, then Failed, and it is tried again.
void SecureLock::wait_for_others_mounts(const DriveNow& now) {
    state_.drive = now;
    for (const std::string& point : now.mount_points) {
        state_.inner_left.push_back({InnerKind::Foreign, point, "", now.device});
    }
    if (!cleaning_ && cleanings_ == 0) {
        clean(); // it may wait long
    }
    wait_for(held_by(state_.holders, state_.inner_left));
}

void SecureLock::try_lock() {
    last_try_us_ = g_get_monotonic_time();
    const std::shared_ptr<Job> job = job_;
    const auto drive = std::make_shared<DriveNow>(state_.drive);
    const auto result = std::make_shared<LockAttempt>();
    step(
        [job, drive, result] {
            *result = lock_drive(job->services.udisks, job->request.container, *drive,
                                 job->tools.opening_number);
        },
        [this, result] { tried(*result); });
}

void SecureLock::tried(const LockAttempt& attempt) {
    busy_ = attempt.held;
    switch (attempt.kind) {
    case LockAttempt::Kind::Locked:
        return lock_over(attempt.message, attempt.gone);
    case LockAttempt::Kind::Failed:
        if (!state_.forced && !refused_) {
            return recheck(attempt.message); // looked into, within the runs of kLockStarts
        }
        refusal_ = attempt.message; // unmounted and still unlocked: giving up would leave it so
        refused_ = true;
        break;
    case LockAttempt::Kind::Busy:
        refused_ = false;
        break;
    }
    if (!state_.holders.complete) {
        return look(); // a holder that was not found yet, rather than another Lock (S3d-1)
    }
    if (!retried_) {
        retried_ = true;
        return after(job_->times.lock_retry_ms, &SecureLock::try_lock, timer_);
    }
    wait_unseen();
}

void SecureLock::wait_unseen() {
    retried_ = false;
    unseen_ = true;
    unseen_hidden_ = state_.holders.hidden;
    if (!cleaning_ && cleanings_ == 0) {
        clean(); // unmounted, but it may wait long: clean now
    }
    wait_for(held_by(state_.holders, state_.inner_left) | kHeldUnseen);
}

bool SecureLock::is_held() const {
    // The unmount was busy, or the last Lock was, with nothing it can see left to end.
    return (state_.forced || busy_) && !ide_ended_;
}

void SecureLock::look() {
    const std::shared_ptr<Job> job = job_;
    const auto devices = std::make_shared<std::vector<dev_t>>(state_.devices);
    const auto inner = std::make_shared<std::vector<InnerMount>>(state_.inner_left);
    const auto result = std::make_shared<LookAgain>();
    step(
        [job, devices, inner, result, held = is_held()] {
            *result =
                look_again(job->request, job->services.udisks, job->tools, *devices, *inner, held);
        },
        [this, result] { looked(*result); });
}

void SecureLock::looked(const LookAgain& look) {
    if (look.gone) {
        return lock_over("", true); // locked elsewhere while it waited
    }
    state_.holders = look.holders;
    state_.inner_left = look.inner_left;
    ide_ended_ = ide_ended_ || look.ide_ended;
    for (const ProgramName& program : look.holders.ended) {
        report_.ended.push_back(guard_text(program.comm));
    }
    const unsigned causes = held_by(look.holders, look.inner_left);
    if (!look.holders.complete) { // who holds it is not known yet: the scan goes on at once
        return wait_for(causes, 0);
    }
    // A scan that failed (/proc could not be listed) is held as by programs it cannot see.
    const unsigned seen = causes & ~kHeldUnseen;
    unseen_ = unseen_ || !look.holders.looked;
    // While the drive stays busy with nothing it can see holding it, Lock is tried again when
    // something that may have held it has gone, or after unseen_retry_ms.
    const bool unseen_may_have_gone =
        look.ide_ended || !look.holders.ended.empty() || look.holders.hidden < unseen_hidden_ ||
        g_get_monotonic_time() - last_try_us_ >= gint64{job_->times.unseen_retry_ms} * 1000;
    if (seen == 0 && (!unseen_ || unseen_may_have_gone)) {
        return try_lock();
    }
    wait_for(causes != 0 ? causes : kHeldUnseen);
}

void SecureLock::wait_for(unsigned causes, std::optional<int> look_ms) {
    causes |= refused_ ? kLockRefused : 0u;
    const bool changed = report_.stage != SecureLockStage::Pending || report_.causes != causes;
    report_.causes = causes;
    after(look_ms.value_or(job_->times.watch_ms), &SecureLock::look, timer_);
    if (changed) {
        tell(SecureLockStage::Pending);
    }
}

void SecureLock::lock_over(const std::string& message, bool gone) {
    lock_ended_ = report_.locked = true;
    report_.gone = gone;
    lock_message_ = message;
    report_.causes = 0;
    if (cleanings_ == 1 && !cleaning_) {
        cleaning_ = true;
        after(job_->times.second_clean_ms, &SecureLock::clean, clean_timer_);
    } else if (cleanings_ == 0 && !cleaning_) {
        clean();
    }
    tell(SecureLockStage::Locked);
}

void SecureLock::clean() {
    cleaning_ = true;
    const std::shared_ptr<Job> job = job_;
    const auto work = std::make_shared<TraceWork>(trace_work(job->request, state_.drive));
    const auto result = std::make_shared<TraceReport>();
    const std::weak_ptr<char> alive = alive_;
    run_on_lock_worker(
        [job, work, result] {
            *result =
                job->tools.clean(*work, job->services.systemd.get(), job->times.gvfs_stop_wait_ms);
        },
        [this, alive, result] {
            if (alive.lock()) {
                cleaned(*result);
            }
        });
}

void SecureLock::cleaned(const TraceReport& traces) {
    cleaning_ = false;
    ++cleanings_;
    report_.traces_removed += traces.removed;
    if (!traces.message.empty()) {
        trace_message_ = traces.message;
    }
    if (cleanings_ == 1 && lock_ended_) {
        cleaning_ = true;
        after(job_->times.second_clean_ms, &SecureLock::clean, clean_timer_);
    }
    report_.done = cleanings_ >= 2 && lock_ended_;
    tell(SecureLockStage::Cleaned);
}

void SecureLock::after(int ms, void (SecureLock::*step)(), GSource*& timer) {
    struct Due {
        SecureLock* self;
        void (SecureLock::*step)();
        GSource** timer;
    };
    drop(timer);
    timer = g_timeout_source_new(static_cast<guint>(ms));
    g_source_set_callback(
        timer,
        [](gpointer data) -> gboolean {
            const Due due = *static_cast<Due*>(data);
            drop(*due.timer); // frees `data` too
            (due.self->*due.step)();
            return G_SOURCE_REMOVE;
        },
        new Due{this, step, &timer}, [](gpointer data) { delete static_cast<Due*>(data); });
    g_source_attach(timer, g_main_context_get_thread_default());
}

void SecureLock::tell(SecureLockStage stage) {
    report_.stage = stage;
    std::string words;
    if (!lock_ended_ && stage != SecureLockStage::Failed &&
        (report_.causes & (kLockRefused | kHeldSilent)) == kLockRefused) {
        words = failure_words(refusal_) + ". Its drive is unmounted, so nothing new can reach its "
                                          "files, and Vermilion keeps trying to lock it.";
    } else if (!lock_ended_ && stage != SecureLockStage::Failed) {
        words = report_.causes != 0 ? pending_message(report_.causes, state_.holders) : "";
    } else if (report_.locked && !lock_message_.empty()) {
        words = "The encrypted project is locked, but " + lock_message_ + ".";
    } else {
        words = lock_message_;
    }
    if (!trace_message_.empty()) {
        words += (words.empty() ? "" : " ") + trace_message_;
    }
    report_.message = guard_text(words);
    if (changed_) {
        changed_(report_); // last: it may destroy this object
    }
}

} // namespace vermilion
