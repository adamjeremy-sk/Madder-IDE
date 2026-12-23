// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the scan for a drive's users with a limit of time: looks that hang cost their time once
// and hide nothing else, their number is limited, and a lock goes on without them.

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "apps/vermilion-guard/drive_finder.h"
#include "apps/vermilion-guard/secure_lock.h"
#include "lock_fixture.h"
#include "test_loop.h"

namespace {

using vermilion::DriveFinder;
using vermilion::DriveFinderTimes;
using vermilion::DriveScan;
using vermilion::DriveUsers;
using vermilion::LockReason;
using vermilion::Result;

constexpr DriveFinderTimes kShort{100, 50, 1000, 300};

// The processes 1 to `count`, each found with its pid; a look at one of `hanging` waits until go().
// It is shared, since a look that hangs outlives its test's finder.
struct Looks : std::enable_shared_from_this<Looks> {
    Looks(int processes, std::vector<pid_t> stuck) : count(processes), hanging(std::move(stuck)) {}
    DriveFinder::Start start() {
        return [self = shared_from_this()](const std::vector<dev_t>&) {
            DriveScan scan;
            for (pid_t pid = 1; pid <= self->count; ++pid) {
                scan.pids.push_back(pid);
            }
            scan.look = [self](pid_t pid, const DriveScan::GoesOn& goes_on) {
                ++self->looked;
                ++self->out;
                const auto& stuck = self->hanging;
                while (std::find(stuck.begin(), stuck.end(), pid) != stuck.end() && !self->gone) {
                    g_usleep(1000);
                }
                for (int step = 0; step < self->steps; ++step) { // slow, but it answers
                    g_usleep(10 * 1000);
                    goes_on();
                }
                --self->out;
                if (pid <= self->others) {
                    return DriveUsers();
                }
                return DriveUsers{
                    {{pid, "p" + std::to_string(pid), 1, vermilion::kHoldFile}}, 0, 0};
            };
            return Result<DriveScan>::ok(scan);
        };
    }
    // The looks that hang return.
    void go() {
        gone = true;
        while (out != 0) {
            g_usleep(1000);
        }
    }
    const int count;
    const std::vector<pid_t> hanging;
    int steps = 0;              // of each look, 10 ms each
    std::atomic<int> others{0}; // the first so many hold nothing
    std::atomic<bool> gone{false};
    std::atomic<int> looked{0};
    std::atomic<int> out{0};
};

std::vector<pid_t> pids_of(const DriveUsers& found) {
    std::vector<pid_t> pids;
    for (const vermilion::DriveUser& user : found.users) {
        pids.push_back(user.pid);
    }
    return pids;
}

TEST(DriveFinderTest, AProcessThatHangsHidesNoOtherAndCostsItsTimeOnce) {
    const auto looks = std::make_shared<Looks>(4, std::vector<pid_t>{2});
    DriveFinder finder(looks->start(), kShort);
    const auto first = finder.find({1}, false);
    ASSERT_TRUE(first);
    EXPECT_EQ(pids_of(first.value()), (std::vector<pid_t>{1, 3, 4}));
    EXPECT_EQ(first.value().hidden, 1);
    EXPECT_TRUE(first.value().complete);
    const auto second = finder.find({1}, false); // no second look at it on top of the first
    EXPECT_EQ(pids_of(second.value()), (std::vector<pid_t>{1, 3, 4}));
    EXPECT_EQ(looks->looked, 7);
    looks->go();
    EXPECT_TRUE(guard_test::iterate_until(
        [&] { return pids_of(finder.find({1}, false).value()).size() == 4; }, 5000));
}

// The time of a whole scan, and the number of looks that hang.
TEST(DriveFinderTest, AScanWhereAllHangsEndsInItsTimeWithFewThreads) {
    std::vector<pid_t> all;
    for (pid_t pid = 1; pid <= 200; ++pid) {
        all.push_back(pid);
    }
    const auto looks = std::make_shared<Looks>(200, all);
    DriveFinder finder(looks->start(), {100, 10, 1000, 1000});
    for (int scan = 0; scan < 10; ++scan) {
        const gint64 start = g_get_monotonic_time();
        const auto found = finder.find({1}, true);
        ASSERT_TRUE(found);
        EXPECT_TRUE(found.value().users.empty());
        EXPECT_GT(found.value().hidden, 0);
        EXPECT_LT(g_get_monotonic_time() - start, 10 * 1000 * 1000); // 1 s, and a loaded computer
    }
    EXPECT_EQ(looks->out, static_cast<int>(vermilion::kMostHungLooks));
    looks->go();
}

// At sleep one that hangs has the short time, not the whole scan's (R5-8).
TEST(DriveFinderTest, AtSleepAProcessThatHangsHasTheShortTime) {
    const auto looks = std::make_shared<Looks>(3, std::vector<pid_t>{1});
    DriveFinder finder(looks->start(), {60000, 50, 120000, 60000});
    const gint64 start = g_get_monotonic_time();
    const auto found = finder.find({1}, true);
    EXPECT_LT(g_get_monotonic_time() - start, 20 * 1000 * 1000); // 50 ms, and a loaded computer
    EXPECT_EQ(pids_of(found.value()), (std::vector<pid_t>{2, 3}));
    looks->go();
}

// A look that takes long but goes on is never passed over: work has no limit, silence has (S3d-1).
TEST(DriveFinderTest, ALookThatGoesOnIsWaitedFor) {
    const auto looks = std::make_shared<Looks>(2, std::vector<pid_t>{});
    looks->steps = 60; // 600 ms, each step far below the silence
    DriveFinder finder(looks->start(), {300, 300, 60000, 60000});
    const auto found = finder.find({1}, true);
    EXPECT_EQ(pids_of(found.value()), (std::vector<pid_t>{1, 2}));
    EXPECT_EQ(found.value().hidden, 0);
    EXPECT_TRUE(found.value().complete);
}

// Scans that are cut short go on where the one before stopped, and the last is complete for all,
// with the holders the first ones found (S3d-1).
TEST(DriveFinderTest, AScanThatWasCutShortGoesOnWhereItStopped) {
    const auto looks = std::make_shared<Looks>(40, std::vector<pid_t>{});
    looks->steps = 2; // 20 ms each, 800 ms in all
    DriveFinder finder(looks->start(), {5000, 5000, 60000, 200});
    int scans = 0;
    std::vector<pid_t> found;
    for (bool complete = false; !complete && scans < 30; ++scans) {
        const auto users = finder.find({1}, true);
        found = pids_of(users.value());
        complete = users.value().complete;
        if (scans == 0) { // the first ones let go: they are looked at once more, no others
            EXPECT_FALSE(complete);
            looks->others = 39;
        }
    }
    EXPECT_GT(scans, 1);
    EXPECT_LT(scans, 30);
    // The last process, and of the first ones those that there was no time to look at again.
    ASSERT_FALSE(found.empty());
    EXPECT_EQ(found.front(), 40);
    EXPECT_TRUE(std::all_of(found.begin() + 1, found.end(), [](pid_t pid) { return pid < 20; }));
}

TEST(DriveFinderTest, AScanThatCannotBeginSaysWhy) {
    DriveFinder finder([](const std::vector<dev_t>&) { return Result<DriveScan>::err({"no"}); });
    const auto found = finder.find({1}, false);
    ASSERT_FALSE(found);
    EXPECT_EQ(found.error().message, "no");
}

class HungScanTest : public guard_test::LockTest, public testing::WithParamInterface<LockReason> {};

// Every process's look hangs, for good: at an idle lock and at sleep the drive is unmounted and
// locked all the same, within the scans' time.
TEST_P(HungScanTest, HoldsNoLock) {
    const auto looks = std::make_shared<Looks>(3, std::vector<pid_t>{1, 2, 3});
    const auto finder = std::make_shared<DriveFinder>(looks->start(), kShort);
    vermilion::LockTools tools = tools_->tools();
    tools.find_users = [finder](const std::vector<dev_t>& devices, bool hurried) {
        return finder->find(devices, hurried);
    };
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    vermilion::SecureLock lock(request(GetParam()), services(), tools, guard_test::kShortTimes);
    lock.start([](const vermilion::SecureLockReport&) {});
    EXPECT_TRUE(guard_test::iterate_until([&lock] { return lock.report().locked; }, 8000));
    EXPECT_FALSE(fake_->has(container_.cleartext));
    looks->go();
}

// Many processes, each slow but answering, one that hangs among them, and the holder last in the
// list, more than one scan has time for: it is found and ended, and nothing is said of a program
// that cannot be seen before every process was looked at (S3d-1).
TEST_P(HungScanTest, FindsTheHolderAtTheEndOfALongList) {
    const auto looks = std::make_shared<Looks>(60, std::vector<pid_t>{7});
    looks->steps = 1; // 10 ms each, 600 ms in all
    looks->others = 59;
    const auto finder = std::make_shared<DriveFinder>(
        looks->start(), DriveFinderTimes{100, 100, 250, 250}); // each scan is cut short
    vermilion::LockTools tools = tools_->tools();
    tools.find_users = [finder](const std::vector<dev_t>& devices, bool hurried) {
        return finder->find(devices, hurried);
    };
    std::atomic<bool> ended{false};
    tools.end_users = [&ended, looks, this, end = tools.end_users](
                          const std::vector<vermilion::DriveUser>& users, int grace_ms) {
        for (const vermilion::DriveUser& user : users) {
            if (user.pid == 60) {
                ended = true;
                looks->others = 60; // it has gone
            }
        }
        return end(users, grace_ms);
    };
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    vermilion::SecureLock lock(request(GetParam()), services(), tools, guard_test::kShortTimes);
    std::vector<unsigned> causes;
    lock.start([&causes, &ended](const vermilion::SecureLockReport& report) {
        if (report.stage == vermilion::SecureLockStage::Pending && !ended) {
            causes.push_back(report.causes);
        }
    });
    EXPECT_TRUE(guard_test::iterate_until([&lock] { return lock.report().locked; }, 20000));
    EXPECT_TRUE(ended);
    ASSERT_FALSE(causes.empty());
    for (const unsigned cause : causes) {
        EXPECT_EQ(cause, vermilion::kStillLooking);
    }
    looks->go();
}

INSTANTIATE_TEST_SUITE_P(Locks, HungScanTest, testing::Values(LockReason::Idle, LockReason::Sleep));

} // namespace
