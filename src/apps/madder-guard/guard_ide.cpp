// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A registered IDE: its end and crash record, its idle source, its last input and its schedule
// checked on a timer.

#include "apps/madder-guard/guard_ide.h"

#include <glib.h>

#include <algorithm>
#include <limits>
#include <utility>

#include "apps/madder-guard/worker_task.h"
#include "project/guard_settings.h"
#include "project/madder_program.h"

namespace madder {

namespace {

void read_on_worker(const std::string& path, std::function<void(int minutes)> answer) {
    const auto minutes = std::make_shared<int>(kDefaultLockMinutes);
    run_on_worker([path, minutes] { *minutes = read_lock_minutes(path); },
                  [minutes, answer = std::move(answer)] { answer(*minutes); });
}

} // namespace

WatchedIde::WatchedIde(std::string id, std::string sender, GuardIde ide, GuardFd crash_pipe,
                       IdleMaker make, GuardTimes times, WatchedIdeEvents events,
                       MinutesReader read)
    : registered_us(g_get_monotonic_time()), id_(std::move(id)), sender_(std::move(sender)),
      ide_(std::move(ide)), times_(times), events_(std::move(events)), make_(std::move(make)),
      read_(read ? std::move(read) : read_on_worker), crash_(std::move(crash_pipe)),
      baseline_us_(registered_us) {
    ide_.maps.clear(); // parsed into facts off the main loop; the text is not kept
}

WatchedIde::~WatchedIde() = default;

void WatchedIde::start() {
    pid_watch_ = std::make_unique<PidWatch>(pid(), [this] {
        // A copy: the service may destroy this IDE, and its events with it, inside the call.
        const auto ended = events_.ended;
        if (ended) {
            ended(crash_.last_record());
        }
    });
    IdleChooserEvents on;
    on.failed = [this](IdleKind kind, const std::string& reason) {
        g_message("The idle source %d of %s did not start: %s", static_cast<int>(kind), id_.c_str(),
                  reason.c_str());
    };
    on.chosen = [this](const IdleSource* source) {
        source_started_us_ = g_get_monotonic_time();
        g_message("%s counts %s", id_.c_str(),
                  source != nullptr ? "its desktop's input" : "only its own input");
    };
    on.stopped = [this](const std::string& reason) {
        g_message("The idle source of %s stopped: %s", id_.c_str(), reason.c_str());
    };
    chooser_ = std::make_unique<IdleChooser>(
        idle_kinds_to_try(ide_), [this](IdleKind kind) { return make_(kind, ide_); },
        std::move(on));
    chooser_->start();
}

void WatchedIde::set_baseline(std::int64_t last_input_us) {
    baseline_us_ = last_input_us;
    check();
}

void WatchedIde::activity() {
    own_input_us_ = g_get_monotonic_time();
    check();
}

void WatchedIde::set_work(bool running) {
    work_ = running;
    check();
}

void WatchedIde::watch_idle(bool open) {
    if (open && (!schedule_ || schedule_->phase() == SchedulePhase::Spent)) {
        schedule_.emplace();
        read_then_check();
    } else if (!open) {
        schedule_.reset();
        timer_.cancel();
        read_timer_.cancel();
        setting_wait_.cancel();
    }
}

bool WatchedIde::counting_down() const {
    return schedule_ && schedule_->phase() == SchedulePhase::CountingDown;
}

std::int64_t WatchedIde::last_input_us(std::int64_t now_us) const {
    std::int64_t last = std::max(baseline_us_, own_input_us_.value_or(baseline_us_));
    const IdleSource* source = chooser_ ? chooser_->source() : nullptr;
    if (source != nullptr) {
        const std::int64_t seen = source->last_input_us(now_us);
        if (seen > source_started_us_ + kSourceStartUs) {
            last = std::max(last, seen);
        }
    }
    return last;
}

void WatchedIde::check() {
    if (!schedule_ || setting_wait_.running()) {
        return;
    }
    const std::int64_t now = g_get_monotonic_time();
    const std::int64_t speed = times_.schedule_speed;
    const std::int64_t last = last_input_us(now);
    // A read of the setting that is late counts as the default when that is sooner.
    const int minutes = read_late_ ? std::min(minutes_, kDefaultLockMinutes) : minutes_;
    ScheduleInput input;
    input.now_us = now * speed;
    input.last_input_us = last * speed;
    if (is_kde_wayland(ide_) && ide_.kde_idle_notice) {
        input.last_input_us = kde_notice_last_input_us(
            input.last_input_us, own_input_us_.value_or(registered_us) * speed, minutes);
    }
    input.lock_minutes = minutes;
    input.work_running = work_;
    input.screen_locked = events_.screen_locked && events_.screen_locked();
    const ScheduleAct act = schedule_->step(input);
    if (act.kind == ScheduleAct::Kind::Countdown) {
        ++countdowns;
    }
    arm(now);
    if (events_.input) {
        events_.input(last);
    }
    if (act.kind != ScheduleAct::Kind::Nothing && events_.act) {
        events_.act(act);
    }
}

void WatchedIde::arm(std::int64_t now_us) {
    const std::int64_t speed = times_.schedule_speed;
    const std::int64_t next = schedule_->next_check(now_us * speed);
    if (next == kNoCheck) {
        timer_.cancel();
        return;
    }
    std::int64_t wait_ms = (next - now_us * speed + speed * 1000 - 1) / (speed * 1000);
    if (counting_down()) {
        wait_ms = std::min<std::int64_t>(wait_ms, times_.countdown_look_ms);
    }
    timer_.start(static_cast<int>(std::clamp<std::int64_t>(wait_ms, 0, 60 * 60 * 1000)), [this] {
        if (schedule_ && schedule_->phase() == SchedulePhase::Watching && !reading_) {
            read_then_check(); // the countdown goes by the setting of now (S3b-2)
        } else {
            check();
        }
    });
}

void WatchedIde::read_then_check() {
    // The next read, never in step with the checks, which each input puts off (S3b-1).
    read_timer_.start(static_cast<int>(kScheduleCheckUs / 1000 / times_.schedule_speed), [this] {
        read_late_ = reading_; // still out: the file does not answer (R2-3)
        read_then_check();
    });
    if (reading_) {
        return check();
    }
    reading_ = true;
    setting_wait_.start(times_.setting_wait_ms, [this] { check(); });
    const std::weak_ptr<char> alive = alive_;
    read_(ide_.config_dir + "/" + kMadderFolder + "/settings.ini", [this, alive](int minutes) {
        if (alive.lock()) {
            reading_ = read_late_ = false;
            minutes_ = minutes;
            setting_wait_.cancel();
            check(); // last: the service may act on it
        }
    });
}

} // namespace madder
