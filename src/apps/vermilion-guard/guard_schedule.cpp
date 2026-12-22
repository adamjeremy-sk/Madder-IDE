// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// GuardSchedule: the rules of guard_schedule.h on the times the service gives.

#include "apps/vermilion-guard/guard_schedule.h"

#include <algorithm>

namespace vermilion {

namespace {

using Kind = ScheduleAct::Kind;

constexpr std::int64_t kUsPerMs = 1000;
constexpr std::int64_t kUsPerSecond = 1000 * kUsPerMs;
constexpr std::int64_t kUsPerMinute = 60 * kUsPerSecond;
constexpr std::int64_t kCountdownUs = kCountdownMs * kUsPerMs;
constexpr std::int64_t kScreenLockConfirmUs = kScreenLockConfirmMs * kUsPerMs;
constexpr std::int64_t kWorkLimitUs = kWorkLimitMs * kUsPerMs;
constexpr std::int64_t kLatestUs = std::numeric_limits<std::int64_t>::max();

// `at` plus `by` (never negative), or the latest time there is when the sum would not fit.
std::int64_t later(std::int64_t at, std::int64_t by) {
    return at > kLatestUs - by ? kLatestUs : at + by;
}

ScheduleAct act(Kind kind) {
    ScheduleAct made;
    made.kind = kind;
    return made;
}

} // namespace

ScheduleAct GuardSchedule::step(const ScheduleInput& input) {
    stepped_ = true;
    if (phase_ == SchedulePhase::Spent) {
        return act(Kind::Nothing);
    }
    const std::int64_t last_input = std::min(input.last_input_us, input.now_us);
    if (phase_ == SchedulePhase::Watching) {
        return watch(input, last_input);
    }
    if (last_input > later(input_us_, kInputJitterUs)) {
        const bool counting = phase_ == SchedulePhase::CountingDown;
        phase_ = SchedulePhase::Watching;
        input_us_ = last_input;
        minutes_ = usable_lock_minutes(input.lock_minutes);
        return act(counting ? Kind::CancelCountdown : Kind::Nothing);
    }
    if (phase_ == SchedulePhase::CountingDown) {
        return input.now_us < lock_at_us_ ? act(Kind::Nothing) : at_lock_time(input);
    }
    return with_work(input);
}

ScheduleAct GuardSchedule::watch(const ScheduleInput& input, std::int64_t last_input) {
    input_us_ = last_input;
    minutes_ = usable_lock_minutes(input.lock_minutes);
    const std::int64_t lock_at = lock_time();
    if (input.now_us < lock_at - kCountdownUs) {
        return act(Kind::Nothing);
    }
    // The whole countdown always, also when the lock time is nearer or past (S3b-1, R3-13).
    phase_ = SchedulePhase::CountingDown;
    lock_at_us_ = std::max(lock_at, later(input.now_us, kCountdownUs));
    ScheduleAct countdown = act(Kind::Countdown);
    countdown.seconds = kCountdownMs / 1000;
    return countdown;
}

ScheduleAct GuardSchedule::at_lock_time(const ScheduleInput& input) {
    if (!work_holds(input)) {
        return spend(input.work_running ? Kind::EndWorkAndLock : Kind::Lock);
    }
    phase_ = SchedulePhase::ScreenAsked;
    asked_at_us_ = input.now_us;
    return act(Kind::LockScreen);
}

ScheduleAct GuardSchedule::with_work(const ScheduleInput& input) {
    if (!work_holds(input)) {
        return spend(input.work_running ? Kind::EndWorkAndLock : Kind::Lock);
    }
    if (phase_ == SchedulePhase::ScreenLocked) {
        // Unlocked with no input since (a locker that died, or was lifted by no input the guard
        // sees): covered once no input has come for kScreenLockConfirmMs.
        unlocked_at_us_ = input.screen_locked               ? kNotUnlocked
                          : unlocked_at_us_ == kNotUnlocked ? input.now_us
                                                            : unlocked_at_us_;
        if (unlocked_at_us_ == kNotUnlocked ||
            input.now_us < later(unlocked_at_us_, kScreenLockConfirmUs)) {
            return act(Kind::Nothing);
        }
        phase_ = SchedulePhase::Covered;
        return act(Kind::Cover);
    }
    if (phase_ != SchedulePhase::ScreenAsked) {
        return act(Kind::Nothing);
    }
    if (input.screen_locked) {
        phase_ = SchedulePhase::ScreenLocked;
        unlocked_at_us_ = kNotUnlocked;
        return act(Kind::Nothing);
    }
    if (input.now_us >= later(asked_at_us_, kScreenLockConfirmUs)) {
        phase_ = SchedulePhase::Covered;
        return act(Kind::Cover);
    }
    return act(Kind::Nothing);
}

bool GuardSchedule::work_holds(const ScheduleInput& input) const {
    return input.work_running && input.now_us < later(input_us_, kWorkLimitUs);
}

ScheduleAct GuardSchedule::spend(Kind kind) {
    phase_ = SchedulePhase::Spent;
    return act(kind);
}

std::int64_t GuardSchedule::lock_time() const {
    return later(input_us_, minutes_ * kUsPerMinute);
}

std::int64_t GuardSchedule::next_check(std::int64_t now_us) const {
    if (phase_ == SchedulePhase::Spent) {
        return kNoCheck;
    }
    if (!stepped_) {
        return now_us;
    }
    std::int64_t due = later(input_us_, kWorkLimitUs);
    if (phase_ == SchedulePhase::Watching) {
        due = lock_time() - kCountdownUs;
    } else if (phase_ == SchedulePhase::CountingDown) {
        due = lock_at_us_;
    } else if (phase_ == SchedulePhase::ScreenAsked) {
        due = std::min(due, later(asked_at_us_, kScreenLockConfirmUs));
    } else if (phase_ == SchedulePhase::ScreenLocked && unlocked_at_us_ != kNotUnlocked) {
        due = std::min(due, later(unlocked_at_us_, kScreenLockConfirmUs));
    }
    return std::clamp(due, now_us, later(now_us, kScheduleCheckUs));
}

} // namespace vermilion
