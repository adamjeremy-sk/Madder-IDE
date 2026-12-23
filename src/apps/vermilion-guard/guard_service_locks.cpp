// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's locks: LockNow and its answer or deadline, one SecureLock per container with its
// reports told to the IDE, a failed lock tried again, sleep and shutdown, and an IDE that ended.

#include <glib.h>

#include <algorithm>
#include <utility>

#include "apps/vermilion-guard/guard_service.h"

namespace vermilion {

namespace {

bool is_sleep(LockReason reason) {
    return reason == LockReason::Sleep || reason == LockReason::Shutdown;
}

} // namespace

LockReason sleep_reason(LogindOperation operation) {
    return operation == LogindOperation::Sleep ? LockReason::Sleep : LockReason::Shutdown;
}

namespace {

// LockNow's reason for a lock of `reason` (Crash and LoginCheck send no LockNow).
GuardLockReason lock_now_reason(LockReason reason) {
    switch (reason) {
    case LockReason::Sleep:
        return GuardLockReason::Sleep;
    case LockReason::Shutdown:
        return GuardLockReason::Shutdown;
    case LockReason::Logout:
        return GuardLockReason::Logout;
    case LockReason::WorkLimit:
        return GuardLockReason::WorkLimit;
    default:
        return GuardLockReason::Idle;
    }
}

} // namespace

void GuardService::lock_ide(WatchedIde& ide, LockReason reason) {
    if (sleeping_ && !is_sleep(reason)) {
        reason = sleep_reason(*sleeping_); // whatever asks for it, logind waits little (R3-3)
    }
    const bool any = std::any_of(ide.containers.begin(), ide.containers.end(),
                                 [this](const auto& open) { return !is_locking(open.second); });
    // A LockNow already asked stands, but sleep and shutdown cut a longer wait short.
    if (any &&
        !(ide.asked && ide.asked->all && (!is_sleep(reason) || is_sleep(ide.asked->reason)))) {
        ask(ide, reason, true);
    }
}

void GuardService::ask(WatchedIde& ide, LockReason reason, bool all) {
    const std::string id = ide.id();
    ide.asked.emplace();
    ide.asked->reason = reason;
    ide.asked->serial = ++next_serial_;
    ide.asked->all = all;
    ide.asked->deadline.start(is_sleep(reason) ? setup_.times.sleep_answer_ms
                                               : setup_.times.answer_ms,
                              [this, id] { start_locks(id, false); });
    GuardSignal signal = guard_signal(GuardSignalKind::LockNow, id);
    signal.reason = lock_now_reason(reason);
    signal.serial = ide.asked->serial;
    emit(ide, signal);
    g_message("Asked %s to get ready for a lock (%s)", id.c_str(),
              guard_lock_reason_name(signal.reason));
}

void GuardService::start_locks(const std::string& id, bool answered) {
    WatchedIde* ide = find(id);
    if (ide == nullptr || !ide->asked) {
        return;
    }
    const LockReason reason = ide->asked->reason;
    const bool all = ide->asked->all;
    ide->asked.reset();
    if (!answered) {
        ide->process->silent();
    }
    if (!all) {
        return settle_sleep(); // the lock it was asked for runs already
    }
    if (ide->counting_down()) {
        emit(*ide, guard_signal(GuardSignalKind::CountdownCancelled, id));
    }
    ide->watch_idle(false); // all it has open is being locked: nothing to count down to (S3b-5)
    for (const auto& [digits, container] : ide->containers) {
        if (is_locking(container)) {
            continue;
        }
        LockRequest request;
        request.container = container;
        request.reason = reason;
        request.ide = ide->process;
        request.folders = ide_trace_folders(ide->ide(), setup_.folders);
        start_lock(std::move(request), id);
    }
    settle_sleep();
}

void GuardService::start_lock(LockRequest request, const std::string& ide) {
    const std::uint64_t key = ++next_lock_;
    g_message("Locking the container %s", request.container.digits.c_str());
    LockJob& job = locks_[key];
    job.ide = ide;
    job.request = std::move(request);
    run_lock(key);
}

void GuardService::run_lock(std::uint64_t key) {
    LockJob& job = locks_.at(key);
    job.settled = false;
    job.request.uid = setup_.uid;
    job.request.core = core(); // the sessions of now
    job.lock = std::make_unique<SecureLock>(
        job.request,
        SecureLockServices{services_.udisks.with_timeout(services_.udisks.timeout_ms()),
                           services_.systemd},
        setup_.tools, setup_.times.lock);
    if (sleeping_) {
        job.lock->hurry(); // whatever its reason: an IDE that crashed or left, a login check (R3-3)
    }
    job.lock->start([this, key](const SecureLockReport& report) { lock_reported(key, report); });
}

bool GuardService::is_locking(const GuardContainer& container) const {
    return std::any_of(locks_.begin(), locks_.end(), [&](const auto& each) {
        return !each.second.over && is_claimed(container, {each.second.request.container});
    });
}

bool GuardService::has_again(const WatchedIde& ide, const LockJob& job) const {
    // Until the lock was told, the container it locks is that one, not one opened again; after
    // that any with its digits is, also when udisks gave it the same loop and device.
    const GuardContainer& locked = job.request.container;
    const auto again = [&](const GuardContainer& each) {
        return each.digits == locked.digits && (job.told || !is_claimed(each, {locked}));
    };
    const auto opening = opening_.find(ide.id());
    return std::any_of(ide.containers.begin(), ide.containers.end(),
                       [&](const auto& open) { return again(open.second); }) ||
           (opening != opening_.end() &&
            std::any_of(opening->second.begin(), opening->second.end(),
                        [&](const Opening& each) { return again(each.container); }));
}

bool GuardService::tell(const LockJob& job, bool locked, const std::string& message) {
    const bool nobodys = find(job.ide) == nullptr;
    bool heard = false;
    for (const auto& [id, ide] : ides_) {
        // A lock with no IDE that never had to wait is nobody's news.
        const bool its = nobodys ? !job.waits.empty() : id == job.ide;
        if (its && !has_again(*ide, job)) {
            GuardSignal signal = guard_signal(GuardSignalKind::Locked, id);
            signal.digits = job.request.container.digits;
            signal.locked = locked;
            signal.message = message;
            emit(*ide, signal);
            heard = true;
        }
    }
    return heard;
}

void GuardService::lock_reported(std::uint64_t key, const SecureLockReport& report) {
    const auto found = locks_.find(key);
    if (found == locks_.end()) {
        return;
    }
    LockJob& job = found->second;
    WatchedIde* ide = job.ide.empty() ? nullptr : find(job.ide);
    const std::string digits = job.request.container.digits;
    if (!report.note_error.empty() && job.note_error != report.note_error) {
        job.note_error = report.note_error;
        // Only its last part, the reason: a path in the project is never logged (S3c-3).
        const std::size_t reason = report.note_error.rfind(": ");
        g_message("The crash note of the container %s could not be written: %s", digits.c_str(),
                  report.note_error.c_str() + (reason == std::string::npos ? 0 : reason + 2));
    }
    const bool waits =
        report.stage == SecureLockStage::Pending || report.stage == SecureLockStage::Failed;
    if (waits && job.waits != report.message) { // a lock that starts again may say the same again
        job.waits = report.message;
        g_message("The container %s is not locked: %s", digits.c_str(), report.message.c_str());
        tell(job, false, report.message);
    }
    const auto open =
        ide != nullptr ? ide->containers.find(digits) : decltype(ide->containers)::iterator();
    const bool has_it = ide != nullptr && open != ide->containers.end() &&
                        is_claimed(open->second, {job.request.container});
    if (report.stage == SecureLockStage::Pending) {
        // A step that does not answer has not unmounted the drive, and while the scan goes on a
        // holder may still be found and ended: sleep goes on waiting (R3-10, S3d-1).
        job.settled = job.settled || (report.causes & (kHeldSilent | kStillLooking)) == 0;
    } else if (report.stage == SecureLockStage::Failed) {
        if (!preparing_ && has_it && !ide->logged_out) {
            job.settled = job.over = true;
            ide->watch_idle(true);     // it stays open: its idle schedule starts again
        } else {                       // nothing else would lock it while it is unlocked (R3-1)
            job.settled = !preparing_; // logind waits a little: tried again at once
            job.again.start(preparing_ ? setup_.times.lock.watch_ms
                                       : setup_.times.lock.unseen_retry_ms,
                            [this, key] { run_lock(key); });
        }
    } else if (report.stage == SecureLockStage::Locked) {
        job.settled = job.over = true;
        if (report.gone) { // locked elsewhere; should that be a mistake, a login check finds it
            check_later(setup_.times.login_recheck_ms);
        }
        if (ide != nullptr) {
            if (has_it) {
                ide->containers.erase(open);
            }
            if (ide->containers.empty()) {
                ide->watch_idle(false);
            } else if (ide->containers.count(digits) != 0) {
                ide->watch_idle(true); // opened again meanwhile: it can be locked from now on
            }
        }
    }
    // Locked is told as soon as udisks shows the drive locked, never held by a cleaning (a
    // thumbnail on a mount that does not answer can hold one for good); a cleaning's words that
    // come later (the recently used files not cleaned) are told in another Locked (R2-2). Never of
    // a project the IDE has open again by then, which it would take as locked (R3-4).
    if (report.locked && job.told != report.message) {
        const bool heard = tell(job, true, report.message);
        if (!job.told || !heard) {
            g_message("The container %s is locked%s%s", digits.c_str(),
                      report.message.empty() ? "" : ": ", report.message.c_str());
        }
        job.told = report.message;
    }
    if (report.done && !job.again.running()) {
        locks_.erase(found); // the lock itself, inside its own report: allowed
    }
    settle_sleep();
}

void GuardService::take_over(WatchedIde& ide, const GuardContainer& container) {
    for (auto each = locks_.begin(); each != locks_.end();) {
        LockJob& job = each->second;
        if (job.over || !is_claimed(container, {job.request.container})) {
            ++each;
        } else if (job.again.running() || job.lock->give_up()) {
            g_message("%s has the container %s open: its lock is given up", ide.id().c_str(),
                      container.digits.c_str());
            each = locks_.erase(each); // the IDE's schedule watches it now
        } else { // its drive is being unmounted, or was: the lock goes on, and the IDE is told
            job.ide = ide.id();
            if (!ide.asked) {
                ask(ide, sleeping_ ? sleep_reason(*sleeping_) : job.request.reason, false);
            }
            ++each;
        }
    }
}

void GuardService::ide_ended(const std::string& id, const std::optional<CrashRecord>& crash) {
    WatchedIde* ide = find(id);
    if (ide == nullptr) {
        return;
    }
    std::optional<CrashNote> note;
    if (crash) {
        note.emplace();
        note->version = ide->ide().version;
        note->started_us = ide->facts.started_us;
        note->ended_us = g_get_real_time();
        note->record = *crash;
        note->maps = ide->facts.maps;
        note->program = ide->facts.program;
        note->names = ide->facts.names;
    }
    g_message("%s %s", id.c_str(), crash ? "crashed" : "ended without a crash record");
    for (const auto& [digits, container] : ide->containers) {
        if (!is_locking(container)) {
            LockRequest request;
            request.container = container;
            request.reason = LockReason::Crash;
            request.folders = ide_trace_folders(ide->ide(), setup_.folders);
            request.crash = note;
            start_lock(std::move(request), {});
        }
    }
    ides_.erase(id);
    check_later(setup_.times.login_recheck_ms); // for what it unlocked and had not told of
    settle_sleep();                             // it may have waited for this IDE's answer
}

void GuardService::preparing(LogindOperation operation) {
    g_message("The computer is about to %s", logind_operation_word(operation));
    sleeping_ = preparing_ = operation;
    const LockReason reason = sleep_reason(operation);
    for (auto& [id, queue] : opening_) {
        for (Opening& each : queue) {
            each.at_sleep = reason;
        }
    }
    sleep_bound_.start(setup_.times.sleep_unknown_ms, [this] { settle_sleep(); });
    for (auto& [key, job] : locks_) {
        if (job.again.running()) {
            job.again.cancel(); // a failed lock waits for its next start: now
            run_lock(key);
        }
        job.lock->hurry(); // a lock started before goes as at sleep from now on (R2-6)
    }
    for (const std::string& id : ide_ids()) {
        if (WatchedIde* ide = find(id)) {
            lock_ide(*ide, reason);
        }
    }
    for (const Suspect& each : std::exchange(suspects_, {})) { // no time left to wait for an IDE
        if (!is_claimed(each.container, claimed_containers())) {
            lock_unwatched(each.container);
        }
    }
    // What else is unlocked with nobody watching it (R4-2): asked now, whatever check is due.
    check_timer_.cancel();
    sweep_.reset();
    login_check(false);
    settle_sleep();
}

bool GuardService::sleep_waits() const {
    // A lock that waits for a holder counts as done: its drive is unmounted by force already.
    const bool locks = std::any_of(locks_.begin(), locks_.end(),
                                   [](const auto& each) { return !each.second.settled; });
    const bool answers = std::any_of(ides_.begin(), ides_.end(), [](const auto& each) {
        return each.second->asked && is_sleep(each.second->asked->reason);
    });
    const bool unknown = opening() != 0 || sweep_ || check_timer_.running();
    return locks || answers || (unknown && sleep_bound_.running());
}

void GuardService::settle_sleep() {
    if (preparing_ && !sleep_waits()) {
        sleep_watch_->release(*preparing_);
        preparing_.reset();
        sleep_bound_.cancel();
    }
}

void GuardService::sleep_over(LogindOperation operation) {
    if (sleeping_ == operation) {
        sleeping_.reset();
        preparing_.reset(); // called off before the guard was done: its locks go on
        sleep_bound_.cancel();
    }
}

} // namespace vermilion
