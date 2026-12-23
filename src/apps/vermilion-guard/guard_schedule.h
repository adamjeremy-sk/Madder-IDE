// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// When an IDE's encrypted projects lock for want of input: the countdown, the lock, and the screen
// locked instead while work still runs. Pure: the caller gives the time and everything it sees.

#pragma once

#include <cstdint>
#include <limits>

#include "project/guard_settings.h"

namespace vermilion {

// The longest time between two checks while the schedule is not spent: a minute.
inline constexpr std::int64_t kScheduleCheckUs = 60 * 1000 * 1000;

// What next_check() gives once the schedule is spent: no check is needed any more.
inline constexpr std::int64_t kNoCheck = std::numeric_limits<std::int64_t>::max();

// A last input that moves forward by no more than this is not input: a source that is polled
// gives a reading that moves by its round trip, with no input at all.
inline constexpr std::int64_t kInputJitterUs = 1000 * 1000;

// What the service sees at one check. Times are microseconds of g_get_monotonic_time()'s clock.
struct ScheduleInput {
    std::int64_t now_us = 0;
    // The last input anywhere on the computer: the later of the idle source's and the IDE's own
    // (Activity). A time later than now counts as now. Once the countdown has started, it is
    // input only when more than kInputJitterUs later than the one the countdown started from.
    std::int64_t last_input_us = 0;
    // The setting, read again before each check (read_lock_minutes). A value outside 1 to 60
    // counts as the default (usable_lock_minutes), as it does in the file.
    int lock_minutes = kDefaultLockMinutes;
    bool work_running = false; // the IDE reports work: a build, the agent, a terminal
    // The IDE's session is locked: its LockedHint, or on XFCE the screensaver's GetActive().
    bool screen_locked = false;
};

// What the service does after a check.
struct ScheduleAct {
    enum class Kind {
        Nothing,
        // The IDE counts down `seconds`, with the names of the programs that will be ended.
        Countdown,
        CancelCountdown, // input came before the lock: the IDE stops counting down
        // logind's Session.Lock on the IDE's session. The countdown ended without a lock, so the
        // service also tells the IDE to stop counting down.
        LockScreen,
        Cover, // the screen did not lock in time while work runs: the IDE covers its window
        Lock,  // LockNow with the reason "idle", then the lock
        // The work is cut off: LockNow with the reason "work-limit", then the lock, which ends
        // the programs that hold the drive.
        EndWorkAndLock,
    };
    Kind kind = Kind::Nothing;
    int seconds = 0; // Countdown only: the seconds left before the lock (kCountdownMs)
};

// Where a schedule is.
enum class SchedulePhase {
    Watching,     // waiting for the countdown's time
    CountingDown, // Countdown given; the lock time is fixed
    ScreenAsked,  // LockScreen given: the screen has kScreenLockConfirmMs to lock
    ScreenLocked, // the screen locked while the work runs (and may have unlocked since)
    Covered,      // Cover given while the work runs
    Spent,        // Lock or EndWorkAndLock given: nothing more
};

// The idle schedule of one registered IDE. The service makes a new one (GuardSchedule{}) when
// that IDE's first encrypted project opens, steps it while the IDE has a project open, and drops
// it when the last one closes or locks. It keeps no clock: the service calls step() at
// next_check(), whenever the work starts or ends or the screen locks or unlocks, and at input
// while a countdown shows (so that it ends at once), each time with all it sees. It is copyable,
// and not thread-safe.
//
// The rules, T being the lock time: the last input plus the lock minutes.
// - Watching: nothing before T less kCountdownMs. Then the countdown starts (Countdown) and T is
//   fixed. A setting changed while watching counts at once, and one
//   changed during the countdown counts from the next countdown. A last input that moves back (an
//   idle source lost) counts at once too while watching; during the countdown it is passed over.
// - Every lock of the schedule is told by the whole countdown. When a check finds T nearer than
//   kCountdownMs, or past (a setting lowered with no input, checks held up, a guard that started
//   again while the person was away), T becomes kCountdownMs from then (S3b-1, S3c-1, R3-13).
// - Input before the lock cancels the countdown (CancelCountdown) and watching starts again from
//   that input. Input is a last input more than kInputJitterUs later than the one the countdown
//   started from (a polled source's reading jitters); input seen at the check where T comes still
//   cancels it, since the lock has not started.
// - At T without work: Lock.
// - At T with work: LockScreen, once, even when the screen is already locked (its lock is then
//   seen at the next check). When the screen has not locked within kScreenLockConfirmMs: Cover,
//   once. A screen seen locked that unlocks with no input seen (a locker that died, or an unlock
//   by no input the guard sees) gives Cover once it has stayed unlocked, still with no input, for
//   kScreenLockConfirmMs (a fingerprint unlock is followed by input within that time).
// - After LockScreen, the work ending with no input meanwhile gives Lock, whether the screen is
//   locked, covered or neither yet. Input meanwhile (the person is back) starts watching again
//   from it, with Nothing: the screen's lock is the desktop's to lift, and the cover the IDE's.
// - With work, kWorkLimitMs (12 hours) after the last input: EndWorkAndLock, also at T when that
//   comes after it.
// - Lock and EndWorkAndLock spend the schedule: every later step gives Nothing. The lock itself,
//   and a lock that stays pending, are the service's.
// - now never goes back (the monotonic clock), and the schedule does not check it. A last input
//   later than now counts as now, and every time is added to without overflow, so a last input of
//   any value gives an answer.
// Sleep, shutdown, logout and the end of the IDE are not the schedule's: the service locks at once.
class GuardSchedule {
public:
    // Checks the rules against `input` and says what to do now. Gives one act per call: when two
    // are due at once (CancelCountdown, and a new countdown already due), next_check() gives now.
    ScheduleAct step(const ScheduleInput& input);

    // When step() should be called next if nothing changes before: the time the next act falls due
    // with the last step's input, or earlier, but never more than kScheduleCheckUs after `now_us`
    // and never before it. `now_us` before the first step; kNoCheck once spent.
    std::int64_t next_check(std::int64_t now_us) const;

    // Where the schedule is now: for example CountingDown while the IDE shows a countdown, which
    // the service cancels itself when the last project closes.
    SchedulePhase phase() const { return phase_; }

private:
    ScheduleAct watch(const ScheduleInput& input, std::int64_t last_input);
    ScheduleAct at_lock_time(const ScheduleInput& input);
    ScheduleAct with_work(const ScheduleInput& input);
    // The work is running and has not reached kWorkLimitMs since the last input.
    bool work_holds(const ScheduleInput& input) const;
    ScheduleAct spend(ScheduleAct::Kind kind);
    std::int64_t lock_time() const; // T from input_us_ and minutes_

    SchedulePhase phase_ = SchedulePhase::Watching;
    bool stepped_ = false;
    // While watching, the last input of the last check; from the countdown on, the last input it
    // started from, which later input is compared with.
    std::int64_t input_us_ = 0;
    int minutes_ = kDefaultLockMinutes; // the lock minutes of the last check while watching
    std::int64_t lock_at_us_ = 0;       // T, fixed when the countdown starts
    std::int64_t asked_at_us_ = 0;      // when LockScreen was given
    // When the locked screen was first seen unlocked again; kNotUnlocked while it is locked.
    static constexpr std::int64_t kNotUnlocked = -1;
    std::int64_t unlocked_at_us_ = kNotUnlocked;
};

} // namespace vermilion
