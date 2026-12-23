// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's login check: the unlocked containers that no registered IDE and no lock of the guard
// claims, found and locked, and the listed projects' traces cleaned.

#include <glib.h>

#include <algorithm>
#include <utility>

#include "apps/vermilion-guard/guard_service.h"

namespace vermilion {

namespace {

// How soon a login check comes that something asks for while the computer prepares to sleep.
constexpr int kSleepRecheckMs = 100;

} // namespace

std::vector<GuardContainer> GuardService::claimed_containers() const {
    std::vector<GuardContainer> claimed;
    for (const auto& [id, ide] : ides_) {
        for (const auto& [digits, container] : ide->containers) {
            claimed.push_back(container);
        }
    }
    for (const auto& [key, job] : locks_) {
        if (!job.over) { // a lock's cleaning that goes on claims nothing
            claimed.push_back(job.request.container);
        }
    }
    // A container an IDE says it opened, still being checked, is that IDE's (R2-9), while it is
    // there: a check that hangs leaves nothing unlocked behind it (R3-8).
    for (const auto& [id, queue] : opening_) {
        for (const Opening& each : queue) {
            if (ides_.count(id) != 0 && !each.closed) {
                claimed.push_back(each.container);
            }
        }
    }
    return claimed;
}

void GuardService::check_later(int ms) {
    ms = preparing_ ? std::min(ms, kSleepRecheckMs) : ms;
    const std::int64_t due = g_get_monotonic_time() + std::int64_t{ms} * 1000;
    if (check_timer_.running() && check_due_us_ <= due) {
        return;
    }
    check_due_us_ = due;
    check_timer_.start(ms, [this] { login_check(false); });
}

void GuardService::login_check(bool clean) {
    clean_due_ = clean_due_ || clean;
    // A check whose find has run past its bound holds no later one: finds are idempotent, and
    // `claimed` and the lock jobs decide what is locked (R2-2).
    const std::int64_t now = g_get_monotonic_time();
    if (sweep_ && now - sweep_started_us_ < std::int64_t{setup_.times.login_find_ms} * 1000) {
        sweep_again_ = true;
        return;
    }
    sweep_again_ = false;
    sweep_started_us_ = now;
    std::vector<TraceFolders> folders;
    std::vector<std::string> skip; // open now: their traces are cleaned at their own lock
    for (const auto& [id, ide] : ides_) {
        const TraceFolders own = ide_trace_folders(ide->ide(), setup_.folders);
        if (std::find(folders.begin(), folders.end(), own) == folders.end()) {
            folders.push_back(own);
        }
    }
    for (const GuardContainer& container : claimed_containers()) {
        skip.push_back(container.digits);
    }
    if (folders.empty()) {
        folders.push_back(setup_.folders);
    }
    // One cleaning at a time: one that hangs keeps its thread, and must not gather more (R3-16).
    const bool cleans = clean_due_ && !cleaning_out_;
    if (!cleans) {
        folders.clear();
    }
    sweep_ =
        std::make_unique<LoginSweep>(services_.udisks.with_timeout(services_.udisks.timeout_ms()),
                                     services_.systemd, setup_.uid, setup_.user, setup_.tools);
    const std::weak_ptr<char> alive = alive_;
    sweep_->start(
        std::move(folders), std::move(skip),
        [this](const GuardContainer& found) { return is_claimed(found, claimed_containers()); },
        [this, cleans](const LoginSweepReport& report) {
            if (cleans) {
                clean_due_ = false;
                cleaning_out_ = true;
            }
            const LoginSweepReport found = report; // this callback and `report` go with the sweep
            GuardService* self = this;
            self->sweep_.reset();
            self->login_checked(found);
        },
        [this, alive](const LoginSweepReport& report) { // nothing waits for the cleaning
            g_message("The login check removed %d traces%s%s", report.traces_removed,
                      report.trace_message.empty() ? "" : ": ", report.trace_message.c_str());
            if (alive.lock()) {
                cleaning_out_ = false;
                if (clean_due_) {
                    login_check(true); // a session came meanwhile
                }
            }
        });
}

void GuardService::login_checked(const LoginSweepReport& report) {
    const std::int64_t now = g_get_monotonic_time();
    const std::int64_t wait_us = std::int64_t{setup_.times.login_recheck_ms} * 1000;
    const std::vector<Suspect> before = std::exchange(suspects_, {});
    std::int64_t next_us = now + wait_us;
    for (const GuardContainer& container : report.unclaimed) {
        const auto seen = std::find_if(before.begin(), before.end(), [&](const Suspect& each) {
            return is_claimed(container, {each.container});
        });
        const std::int64_t since = seen != before.end() ? seen->since_us : now;
        // An IDE tells of a project only once it has mounted and checked it: while one is here,
        // what nobody claims is given that time (R3-9).
        if (ides_.empty() || sleeping_ || now - since >= wait_us) {
            lock_unwatched(container);
        } else {
            suspects_.push_back({container, since});
            next_us = std::min(next_us, since + wait_us);
        }
    }
    if (!report.error.empty()) { // what is unlocked is not known: asked again (R3-1)
        g_message("The login check found nothing: %s", report.error.c_str());
        suspects_ = before;
        check_later(setup_.times.lock.unseen_retry_ms);
    } else if (!suspects_.empty()) {
        check_later(static_cast<int>((next_us - now) / 1000) + 1);
    }
    ++login_checks_;
    if (std::exchange(sweep_again_, false)) {
        login_check(false);
    }
    settle_sleep(); // it may have waited for this check
}

void GuardService::lock_unwatched(const GuardContainer& container) {
    LockRequest request;
    request.container = container;
    request.reason = LockReason::LoginCheck;
    request.folders = ides_.empty()
                          ? setup_.folders
                          : ide_trace_folders(ides_.begin()->second->ide(), setup_.folders);
    start_lock(std::move(request), {});
}

} // namespace vermilion
