// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a registered IDE's schedule on its timer: a read of the lock minutes that does not
// answer (a home on a network mount that is gone) never holds the idle lock back.

#include "apps/madder-guard/guard_ide.h"

#include <fcntl.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "service_fixture.h"
#include "test_loop.h"

namespace {

using Kind = madder::ScheduleAct::Kind;

// A WatchedIde of this process at the service tests' speed (5 lock minutes in 1.5 s), whose
// settings are read by `read`; the acts it asks for go into `acts`.
std::unique_ptr<madder::WatchedIde>
watched_ide(std::vector<Kind>& acts, madder::MinutesReader read,
            const madder::GuardTimes& times = guard_test::short_guard_times(),
            std::function<void(std::int64_t)> checked = nullptr) {
    int ends[2] = {-1, -1};
    EXPECT_EQ(::pipe2(ends, O_CLOEXEC), 0);
    ::close(ends[1]); // no crash record comes
    madder::GuardIde ide;
    ide.pid = static_cast<std::uint32_t>(::getpid());
    ide.config_dir = "/nowhere"; // the reader is the test's
    madder::WatchedIdeEvents on;
    on.act = [&acts](const madder::ScheduleAct& act) { acts.push_back(act.kind); };
    on.input = std::move(checked);
    const madder::IdleMaker maker = [](madder::IdleKind, const madder::GuardIde&) {
        return std::unique_ptr<madder::IdleSource>(std::make_unique<guard_test::FakeIdleSource>());
    };
    auto watched = std::make_unique<madder::WatchedIde>(
        "ide-1", ":1.1", ide, madder::GuardFd(ends[0]), maker, times, on, std::move(read));
    watched->start();
    watched->watch_idle(true);
    return watched;
}

bool has(const std::vector<Kind>& acts, Kind kind) {
    return std::find(acts.begin(), acts.end(), kind) != acts.end();
}

// The read never answers: the countdown and the lock still come at the default's times (R2-3).
TEST(WatchedIdeTest, ASettingThatIsNeverReadHoldsNoLockBack) {
    std::vector<Kind> acts;
    int reads = 0;
    const auto ide = watched_ide(acts, [&reads](const std::string&, std::function<void(int)>) {
        ++reads; // never answers
    });
    EXPECT_TRUE(guard_test::iterate_until([&acts] { return has(acts, Kind::Lock); }, 5000));
    EXPECT_TRUE(has(acts, Kind::Countdown));
    EXPECT_EQ(reads, 1); // the read still out is not asked again
}

// A read that never answers, on the real clock: the first check comes when the wait for it is over,
// not only with the next reading a minute later (R4-11).
TEST(WatchedIdeTest, TheFirstCheckComesWhenTheWaitForTheSettingEnds) {
    std::vector<Kind> acts;
    int checks = 0;
    madder::GuardTimes times = guard_test::short_guard_times();
    times.schedule_speed = 1;
    const auto ide = watched_ide(
        acts, [](const std::string&, std::function<void(int)>) {}, times,
        [&checks](std::int64_t) { ++checks; });
    EXPECT_EQ(checks, 0);
    EXPECT_TRUE(guard_test::iterate_until([&checks] { return checks > 0; }, 10000));
}

// The setting read once as 60 minutes, then its file stops answering: from the next timed check
// the sooner default counts, so the lock comes at 5 minutes rather than 60 (sooner, never later).
TEST(WatchedIdeTest, ALateReadCountsTheSoonerOfTheLastValueAndTheDefault) {
    std::vector<Kind> acts;
    int reads = 0;
    const auto ide =
        watched_ide(acts, [&reads](const std::string&, std::function<void(int)> answer) {
            if (++reads == 1) {
                answer(60);
            }
        });
    // 60 minutes would take 18 s here; the default's 5 take 1.5 s.
    EXPECT_TRUE(guard_test::iterate_until([&acts] { return has(acts, Kind::Lock); }, 6000));
    EXPECT_TRUE(has(acts, Kind::Countdown));
    EXPECT_EQ(reads, 2);
}

// The lock time is the IDE's own: below the settings folder it named, in Madder's folder, where the
// IDE writes it (tests/project/madder_program_test.cpp holds the IDE's side).
TEST(WatchedIdeTest, ReadsTheSettingsTheIdeWrites) {
    std::vector<Kind> acts;
    std::string asked;
    const auto ide =
        watched_ide(acts, [&asked](const std::string& path, std::function<void(int)> answer) {
            asked = path;
            answer(5);
        });
    ide->activity();
    EXPECT_TRUE(guard_test::iterate_until([&asked] { return !asked.empty(); }, 10000));
    EXPECT_EQ(asked, "/nowhere/madder/settings.ini");
}

// 1 minute set (300 ms here), and input just after the project opened: the setting is known before
// the first check, so the countdown comes before the lock (S3b-1).
TEST(WatchedIdeTest, TheFirstLockAtOneMinuteHasItsCountdown) {
    std::vector<Kind> acts;
    const auto ide = watched_ide(acts, [](const std::string&, std::function<void(int)> answer) {
        g_timeout_add(
            20,
            [](gpointer data) -> gboolean {
                const std::unique_ptr<std::function<void(int)>> answer(
                    static_cast<std::function<void(int)>*>(data));
                (*answer)(1);
                return G_SOURCE_REMOVE;
            },
            new std::function<void(int)>(std::move(answer)));
    });
    ide->activity();
    const gint64 start = g_get_monotonic_time();
    EXPECT_TRUE(guard_test::iterate_until([&acts] { return has(acts, Kind::Lock); }, 10000));
    EXPECT_LT(g_get_monotonic_time() - start, 1200 * 1000); // not the default's 1.5 s
    EXPECT_EQ(acts.front(), Kind::Countdown);
}

// The setting raised from 1 minute to 60 just after the last input: the countdown that 1 minute
// would bring does not come, since the setting is read before it (S3b-2).
TEST(WatchedIdeTest, ASettingRaisedCountsAtTheNextCountdown) {
    std::vector<Kind> acts;
    int minutes = 1;
    const auto ide = watched_ide(
        acts, [&minutes](const std::string&, std::function<void(int)> answer) { answer(minutes); });
    ide->activity();
    minutes = 60;
    guard_test::iterate_for(1500); // five times the old lock time
    EXPECT_TRUE(acts.empty());
}

// Input that never stops puts off every check, never the reading of the setting (S3b-1).
TEST(WatchedIdeTest, InputNeverPutsTheReadingOfTheSettingOff) {
    std::vector<Kind> acts;
    int reads = 0;
    const auto ide =
        watched_ide(acts, [&reads](const std::string&, std::function<void(int)> answer) {
            ++reads;
            answer(5);
        });
    EXPECT_TRUE(guard_test::iterate_until(
        [&] {
            ide->activity();
            return reads == 3;
        },
        10000));
    EXPECT_TRUE(acts.empty());
}

// 60 minutes set, idle for more than 5, and one read that takes long: the default counts meanwhile,
// and its time is past: the countdown comes first, never a lock at once (R3-13).
TEST(WatchedIdeTest, ALateReadNeverLocksWithoutTheCountdown) {
    std::vector<Kind> acts;
    int reads = 0;
    const auto ide =
        watched_ide(acts, [&reads](const std::string&, std::function<void(int)> answer) {
            if (++reads <= 8) { // 8 minutes: 2.4 s
                answer(60);
            }
        });
    EXPECT_TRUE(guard_test::iterate_until([&acts] { return has(acts, Kind::Lock); }, 10000));
    EXPECT_EQ(acts, (std::vector<Kind>{Kind::Countdown, Kind::Lock}));
}

// A late read that answers at last counts, and the default no longer does (R3-18's N5).
TEST(WatchedIdeTest, ALateReadThatAnswersEndsTheDefaultsPart) {
    std::vector<Kind> acts;
    int reads = 0;
    std::function<void(int)> late;
    const auto ide = watched_ide(acts, [&](const std::string&, std::function<void(int)> answer) {
        if (++reads == 2) {
            late = std::move(answer);
        } else {
            answer(60);
        }
    });
    ASSERT_TRUE(guard_test::iterate_until([&reads] { return reads == 2; }, 5000));
    guard_test::iterate_for(400); // the next was due: it is late, and the default counts
    ide->activity();
    ASSERT_TRUE(late != nullptr);
    late(60);
    guard_test::iterate_for(2500); // the default's 5 minutes take 1.5 s
    EXPECT_TRUE(acts.empty());
}

} // namespace
