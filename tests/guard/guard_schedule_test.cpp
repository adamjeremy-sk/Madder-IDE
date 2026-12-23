// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's idle schedule: timelines of input, work, the screen's lock and the setting,
// each check against the act and the next check the rules give.

#include "apps/vermilion-guard/guard_schedule.h"

#include <gtest/gtest.h>

#include <climits>
#include <cstdint>
#include <limits>
#include <ostream>
#include <string>
#include <vector>

namespace vermilion {

// Names the acts in GoogleTest's messages.
void PrintTo(ScheduleAct::Kind kind, std::ostream* out) {
    const char* names[] = {"Nothing", "Countdown", "CancelCountdown", "LockScreen",
                           "Cover",   "Lock",      "EndWorkAndLock"};
    *out << names[static_cast<int>(kind)];
}

} // namespace vermilion

namespace {

using vermilion::GuardSchedule;
using vermilion::kNoCheck;
using vermilion::kScheduleCheckUs;
using vermilion::ScheduleInput;
using vermilion::SchedulePhase;
using K = vermilion::ScheduleAct::Kind;

constexpr std::int64_t kMs = 1000;        // a millisecond, in microseconds
constexpr std::int64_t kS = 1000 * kMs;   // a second
constexpr std::int64_t kH12 = 43200 * kS; // 12 hours
constexpr std::int64_t kLatest = std::numeric_limits<std::int64_t>::max();
constexpr std::int64_t kEarliest = std::numeric_limits<std::int64_t>::min();
constexpr bool kWork = true;
constexpr bool kIdle = false; // no work runs
constexpr bool kLocked = true;
constexpr bool kOpen = false; // the screen is not locked

// One check: what the service sees, then what the schedule must give.
struct Row {
    std::int64_t now;
    std::int64_t input; // the last input
    int minutes;
    bool work;
    bool locked;
    K act;
    int seconds;       // Countdown's seconds; 0 with every other act
    std::int64_t next; // next_check(now) after the step
};

struct Timeline {
    const char* name;
    std::vector<Row> rows;
};

void PrintTo(const Timeline& timeline, std::ostream* out) {
    *out << timeline.name;
}

ScheduleInput input_of(const Row& row, std::int64_t now) {
    ScheduleInput input;
    input.now_us = now;
    input.last_input_us = row.input;
    input.lock_minutes = row.minutes;
    input.work_running = row.work;
    input.screen_locked = row.locked;
    return input;
}

// Nothing is due before next_check(): a copy of the schedule stepped with the same input at times
// between now and `next` gives Nothing.
void expect_nothing_before(const GuardSchedule& schedule, const Row& row, std::int64_t next) {
    if (next == kNoCheck || next - row.now < 2) {
        return;
    }
    const std::int64_t span = next - row.now - 2; // from now + 1 to next - 1
    for (int part = 0; part <= 8; ++part) {
        const std::int64_t at = row.now + 1 + span * part / 8;
        GuardSchedule copy = schedule;
        EXPECT_EQ(copy.step(input_of(row, at)).kind, K::Nothing) << "stepped early at " << at;
    }
}

class ScheduleTimeline : public ::testing::TestWithParam<Timeline> {};

TEST_P(ScheduleTimeline, GivesTheActsAndChecksOfTheRules) {
    GuardSchedule schedule;
    const std::vector<Row>& rows = GetParam().rows;
    for (std::size_t index = 0; index < rows.size(); ++index) {
        const Row& row = rows[index];
        SCOPED_TRACE("row " + std::to_string(index + 1) + ", now " + std::to_string(row.now));
        const vermilion::ScheduleAct act = schedule.step(input_of(row, row.now));
        EXPECT_EQ(act.kind, row.act);
        EXPECT_EQ(act.seconds, row.seconds);
        const std::int64_t next = schedule.next_check(row.now);
        EXPECT_EQ(next, row.next);
        if (next != kNoCheck) {
            EXPECT_GE(next, row.now);
            EXPECT_LE(next - row.now, kScheduleCheckUs);
        }
        expect_nothing_before(schedule, row, next);
    }
}

// The lock time T is the last input plus the minutes (5 unless a row says otherwise): T - 30 s
// starts the countdown. Columns: now, last input, minutes, work, screen, act, seconds, next check.
const std::vector<Timeline> kTimelines = {
    {"NoWorkCountsDownThenLocks",
     {{0, 0, 5, kIdle, kOpen, K::Nothing, 0, 60 * kS},
      {60 * kS, 0, 5, kIdle, kOpen, K::Nothing, 0, 120 * kS},
      {240 * kS, 0, 5, kIdle, kOpen, K::Nothing, 0, 270 * kS},
      {270 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {299 * kS, 0, 5, kIdle, kOpen, K::Nothing, 0, 300 * kS},
      {300 * kS, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck},
      {360 * kS, 360 * kS, 5, kIdle, kOpen, K::Nothing, 0, kNoCheck}}},
    {"TheLockTimeFollowsTheLastInput",
     {{0, 0, 5, kIdle, kOpen, K::Nothing, 0, 60 * kS},
      {200 * kS, 150 * kS, 5, kIdle, kOpen, K::Nothing, 0, 260 * kS},
      {260 * kS, 150 * kS, 5, kIdle, kOpen, K::Nothing, 0, 320 * kS},
      {420 * kS, 150 * kS, 5, kIdle, kOpen, K::Countdown, 30, 450 * kS},
      {450 * kS, 150 * kS, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"InputDuringTheCountdownCancelsIt",
     {{270 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {280 * kS, 280 * kS, 5, kIdle, kOpen, K::CancelCountdown, 0, 340 * kS},
      {340 * kS, 280 * kS, 5, kIdle, kOpen, K::Nothing, 0, 400 * kS},
      {550 * kS, 280 * kS, 5, kIdle, kOpen, K::Countdown, 30, 580 * kS},
      {580 * kS, 280 * kS, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    // A polled source's reading moves by its round trip: no more than kInputJitterUs is no input.
    {"AJitteringLastInputNeverCancelsTheCountdown",
     {{270 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {272 * kS, 3 * kMs, 5, kIdle, kOpen, K::Nothing, 0, 300 * kS},
      {280 * kS, kS, 5, kIdle, kOpen, K::Nothing, 0, 300 * kS},
      {290 * kS, kS + 1, 5, kIdle, kOpen, K::CancelCountdown, 0, 290 * kS},
      {290 * kS, kS + 1, 5, kIdle, kOpen, K::Countdown, 30, 320 * kS}}},
    {"InputSeenAtTheLockTimeStillCancelsIt",
     {{270 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 299500 * kMs, 5, kIdle, kOpen, K::CancelCountdown, 0, 360 * kS},
      {569500 * kMs, 299500 * kMs, 5, kIdle, kOpen, K::Countdown, 30, 599500 * kMs},
      {599500 * kMs, 299500 * kMs, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"TheCountdownAndTheLockComeOnTheMicrosecond",
     {{270 * kS - 1, 0, 5, kIdle, kOpen, K::Nothing, 0, 270 * kS},
      {270 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS - 1, 0, 5, kIdle, kOpen, K::Nothing, 0, 300 * kS},
      {300 * kS, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    // The whole countdown comes first whenever a check finds the lock time near or past (S3b-1).
    {"ALateCheckBeforeTheLockTimeGivesTheWholeCountdown",
     {{285500 * kMs, 0, 5, kIdle, kOpen, K::Countdown, 30, 315500 * kMs},
      {300 * kS, 0, 5, kIdle, kOpen, K::Nothing, 0, 315500 * kMs},
      {315500 * kMs, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"ACheckAtTheLockTimeGivesTheWholeCountdown",
     {{300 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 330 * kS},
      {330 * kS, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"ACheckAnHourAfterTheLockTimeGivesTheWholeCountdown",
     {{3900 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 3930 * kS},
      {3930 * kS, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"ALateCheckWithWorkCountsDownThenLocksTheScreen",
     {{400 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 430 * kS},
      {430 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 435 * kS},
      {435 * kS, 0, 5, kWork, kOpen, K::Cover, 0, 495 * kS}}},
    {"ASettingChangedDuringTheCountdownCountsFromTheNextOne",
     {{270 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {280 * kS, 0, 1, kIdle, kOpen, K::Nothing, 0, 300 * kS},
      {290 * kS, 290 * kS, 1, kIdle, kOpen, K::CancelCountdown, 0, 320 * kS},
      {320 * kS, 290 * kS, 1, kIdle, kOpen, K::Countdown, 30, 350 * kS},
      {330 * kS, 290 * kS, 60, kIdle, kOpen, K::Nothing, 0, 350 * kS},
      {350 * kS, 290 * kS, 60, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"ASettingRaisedWhileWatchingCountsAtOnce",
     {{0, 0, 5, kIdle, kOpen, K::Nothing, 0, 60 * kS},
      {240 * kS, 0, 10, kIdle, kOpen, K::Nothing, 0, 300 * kS},
      {570 * kS, 0, 10, kIdle, kOpen, K::Countdown, 30, 600 * kS},
      {600 * kS, 0, 10, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"ASettingLoweredWhileWatchingCountsAtOnce",
     {{0, 0, 10, kIdle, kOpen, K::Nothing, 0, 60 * kS},
      {100 * kS, 0, 2, kIdle, kOpen, K::Countdown, 30, 130 * kS},
      {130 * kS, 0, 2, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"ASettingLoweredPastTheLockTimeCountsDownFirst",
     {{0, 0, 10, kIdle, kOpen, K::Nothing, 0, 60 * kS},
      {100 * kS, 0, 1, kIdle, kOpen, K::Countdown, 30, 130 * kS},
      {110 * kS, 110 * kS, 1, kIdle, kOpen, K::CancelCountdown, 0, 140 * kS}}},
    {"MinutesOutsideTheRangeCountAsTheDefault",
     {{0, 0, 0, kIdle, kOpen, K::Nothing, 0, 60 * kS},
      {60 * kS, 0, 61, kIdle, kOpen, K::Nothing, 0, 120 * kS},
      {120 * kS, 0, -1, kIdle, kOpen, K::Nothing, 0, 180 * kS},
      {240 * kS, 0, INT_MAX, kIdle, kOpen, K::Nothing, 0, 270 * kS},
      {270 * kS, 0, INT_MIN, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 0, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"OneAndSixtyMinutesAreKept",
     {{0, 0, 1, kIdle, kOpen, K::Nothing, 0, 30 * kS},
      {30 * kS, 0, 1, kIdle, kOpen, K::Countdown, 30, 60 * kS},
      {40 * kS, 40 * kS, 60, kIdle, kOpen, K::CancelCountdown, 0, 100 * kS},
      {3610 * kS, 40 * kS, 60, kIdle, kOpen, K::Countdown, 30, 3640 * kS},
      {3640 * kS, 40 * kS, 60, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"AnInputTimeLaterThanNowCountsAsNow",
     {{100 * kS, 110 * kS, 1, kIdle, kOpen, K::Nothing, 0, 130 * kS},
      {130 * kS, 110 * kS, 1, kIdle, kOpen, K::Nothing, 0, 140 * kS},
      {140 * kS, 110 * kS, 1, kIdle, kOpen, K::Countdown, 30, 170 * kS},
      {150 * kS, kLatest, 1, kIdle, kOpen, K::CancelCountdown, 0, 180 * kS},
      {180 * kS, kLatest, 1, kIdle, kOpen, K::Nothing, 0, 210 * kS}}},
    {"AnInputLongAgoCountsDownThenLocks",
     {{0, kEarliest, 5, kIdle, kOpen, K::Countdown, 30, 30 * kS},
      {30 * kS, kEarliest, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"AnInputLongAgoCountsDownThenEndsTheWork",
     {{0, kEarliest, 5, kWork, kOpen, K::Countdown, 30, 30 * kS},
      {30 * kS, kEarliest, 5, kWork, kOpen, K::EndWorkAndLock, 0, kNoCheck}}},
    {"AnInputThatMovesBackCountsOnlyWhileWatching",
     {{200 * kS, 200 * kS, 5, kIdle, kOpen, K::Nothing, 0, 260 * kS},
      {250 * kS, 100 * kS, 5, kIdle, kOpen, K::Nothing, 0, 310 * kS},
      {370 * kS, 100 * kS, 5, kIdle, kOpen, K::Countdown, 30, 400 * kS},
      {380 * kS, 50 * kS, 5, kIdle, kOpen, K::Nothing, 0, 400 * kS},
      {400 * kS, 50 * kS, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"AnOldInputSeenLateCancelsThenCountsDownAtOnce",
     {{270 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {299 * kS, 2 * kS, 5, kIdle, kOpen, K::CancelCountdown, 0, 299 * kS},
      {299 * kS, 2 * kS, 5, kIdle, kOpen, K::Countdown, 30, 329 * kS},
      {329 * kS, 2 * kS, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"WorkLocksTheScreenThenLocksWhenItEnds",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {301 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 361 * kS},
      {361 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 421 * kS},
      {400 * kS, 0, 5, kIdle, kLocked, K::Lock, 0, kNoCheck}}},
    {"WorkEndingBeforeTheScreenLocksLocks",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {302 * kS, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"WithNoScreenLockTheIdeCoversItsWindow",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {305 * kS - 1, 0, 5, kWork, kOpen, K::Nothing, 0, 305 * kS},
      {305 * kS, 0, 5, kWork, kOpen, K::Cover, 0, 365 * kS},
      {365 * kS, 0, 5, kWork, kOpen, K::Nothing, 0, 425 * kS},
      {366 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 426 * kS},
      {500 * kS, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    {"AScreenAlreadyLockedIsAskedOnceAndNeverCovered",
     {{270 * kS, 0, 5, kWork, kLocked, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kLocked, K::LockScreen, 0, 305 * kS},
      {300 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 360 * kS},
      {306 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 366 * kS}}},
    // A locker that died, or an unlock by no input the guard sees: covered after a while.
    {"AScreenThatUnlocksWithNoInputIsCoveredAfterAWhile",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {301 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 361 * kS},
      {400 * kS, 0, 5, kWork, kOpen, K::Nothing, 0, 405 * kS},
      {402 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 462 * kS}, // locked again: forgotten
      {403 * kS, 0, 5, kWork, kOpen, K::Nothing, 0, 408 * kS},
      {408 * kS, 0, 5, kWork, kOpen, K::Cover, 0, 468 * kS},
      {500 * kS, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
    // Input soon after the unlock (a fingerprint, then the person types): watching again.
    {"InputSoonAfterAnUnlockStartsWatchingAgain",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {301 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 361 * kS},
      {400 * kS, 0, 5, kWork, kOpen, K::Nothing, 0, 405 * kS},
      {403 * kS, 402 * kS, 5, kWork, kOpen, K::Nothing, 0, 463 * kS}}},
    {"InputAfterLockScreenStartsWatchingAgain",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {301 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 361 * kS},
      {500 * kS, 500 * kS, 5, kWork, kLocked, K::Nothing, 0, 560 * kS},
      {770 * kS, 500 * kS, 5, kWork, kLocked, K::Countdown, 30, 800 * kS},
      {800 * kS, 500 * kS, 5, kWork, kLocked, K::LockScreen, 0, 805 * kS},
      {800500 * kMs, 500 * kS, 5, kWork, kLocked, K::Nothing, 0, 860500 * kMs}}},
    {"InputWhileTheScreenIsAskedStartsWatchingAgain",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {303 * kS, 303 * kS, 5, kWork, kOpen, K::Nothing, 0, 363 * kS},
      {305 * kS, 303 * kS, 5, kWork, kOpen, K::Nothing, 0, 365 * kS}}},
    {"InputUnderTheCoverStartsWatchingAgain",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {305 * kS, 0, 5, kWork, kOpen, K::Cover, 0, 365 * kS},
      {310 * kS, 310 * kS, 5, kWork, kOpen, K::Nothing, 0, 370 * kS},
      {580 * kS, 310 * kS, 5, kWork, kOpen, K::Countdown, 30, 610 * kS},
      {610 * kS, 310 * kS, 5, kWork, kOpen, K::LockScreen, 0, 615 * kS},
      {615 * kS, 310 * kS, 5, kWork, kOpen, K::Cover, 0, 675 * kS}}},
    {"TwelveHoursWithoutInputEndTheWork",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS},
      {301 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 361 * kS},
      {kH12 - 60 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, kH12},
      {kH12 - 1, 0, 5, kWork, kLocked, K::Nothing, 0, kH12},
      {kH12, 0, 5, kWork, kLocked, K::EndWorkAndLock, 0, kNoCheck}}},
    {"TwelveHoursCountFromTheLastInputUnderTheCover",
     {{1000 * kS, 1000 * kS, 5, kWork, kOpen, K::Nothing, 0, 1060 * kS},
      {1270 * kS, 1000 * kS, 5, kWork, kOpen, K::Countdown, 30, 1300 * kS},
      {1300 * kS, 1000 * kS, 5, kWork, kOpen, K::LockScreen, 0, 1305 * kS},
      {1305 * kS, 1000 * kS, 5, kWork, kOpen, K::Cover, 0, 1365 * kS},
      {kH12 + 999 * kS, 1000 * kS, 5, kWork, kOpen, K::Nothing, 0, kH12 + 1000 * kS},
      {kH12 + 1000 * kS, 1000 * kS, 5, kWork, kOpen, K::EndWorkAndLock, 0, kNoCheck}}},
    {"ALateCheckAfterTwelveHoursCountsDownThenEndsTheWork",
     {{kH12, 0, 5, kWork, kOpen, K::Countdown, 30, kH12 + 30 * kS},
      {kH12 + 30 * kS, 0, 5, kWork, kOpen, K::EndWorkAndLock, 0, kNoCheck}}},
    {"WorkStartingDuringTheCountdownLocksTheScreen",
     {{270 * kS, 0, 5, kIdle, kOpen, K::Countdown, 30, 300 * kS},
      {290 * kS, 0, 5, kWork, kOpen, K::Nothing, 0, 300 * kS},
      {300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS}}},
    {"WorkEndingDuringTheCountdownLocks",
     {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS},
      {290 * kS, 0, 5, kIdle, kOpen, K::Nothing, 0, 300 * kS},
      {300 * kS, 0, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}}},
};

INSTANTIATE_TEST_SUITE_P(Rules, ScheduleTimeline, ::testing::ValuesIn(kTimelines),
                         [](const ::testing::TestParamInfo<Timeline>& info) {
                             return std::string(info.param.name);
                         });

TEST(GuardSchedule, AsksForACheckAtOnceBeforeItsFirstStep) {
    const GuardSchedule schedule;
    EXPECT_EQ(schedule.next_check(42 * kS), 42 * kS);
    EXPECT_EQ(schedule.phase(), SchedulePhase::Watching);
}

TEST(GuardSchedule, ItsPhaseFollowsTheActs) {
    struct Case {
        Row row;
        SchedulePhase phase;
    };
    const Case cases[] = {
        {{0, 0, 5, kWork, kOpen, K::Nothing, 0, 60 * kS}, SchedulePhase::Watching},
        {{270 * kS, 0, 5, kWork, kOpen, K::Countdown, 30, 300 * kS}, SchedulePhase::CountingDown},
        {{300 * kS, 0, 5, kWork, kOpen, K::LockScreen, 0, 305 * kS}, SchedulePhase::ScreenAsked},
        {{301 * kS, 0, 5, kWork, kLocked, K::Nothing, 0, 361 * kS}, SchedulePhase::ScreenLocked},
        {{400 * kS, 400 * kS, 5, kWork, kLocked, K::Nothing, 0, 460 * kS}, SchedulePhase::Watching},
        {{670 * kS, 400 * kS, 5, kWork, kOpen, K::Countdown, 30, 700 * kS},
         SchedulePhase::CountingDown},
        {{700 * kS, 400 * kS, 5, kWork, kOpen, K::LockScreen, 0, 705 * kS},
         SchedulePhase::ScreenAsked},
        {{705 * kS, 400 * kS, 5, kWork, kOpen, K::Cover, 0, 765 * kS}, SchedulePhase::Covered},
        {{706 * kS, 400 * kS, 5, kIdle, kOpen, K::Lock, 0, kNoCheck}, SchedulePhase::Spent},
    };
    GuardSchedule schedule;
    for (const Case& one : cases) {
        SCOPED_TRACE(one.row.now);
        EXPECT_EQ(schedule.step(input_of(one.row, one.row.now)).kind, one.row.act);
        EXPECT_EQ(schedule.phase(), one.phase);
    }
}

} // namespace
