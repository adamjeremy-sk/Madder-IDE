// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the secure lock where it must neither give up nor hold back, against the fake udisks
// with fake finders and enders: a Lock refused (or not answered) after a polite unmount, a lock
// hurried when sleep comes while it runs, a step that does not answer, and the lock's own pool.

#include "apps/vermilion-guard/secure_lock.h"

#include <fcntl.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "apps/vermilion-guard/worker_task.h"
#include "lock_fixture.h"
#include "project/guard_settings.h"
#include "test_loop.h"

namespace {

using guard_test::fake_scan;
using guard_test::fake_user;
using vermilion::SecureLockReport;
using vermilion::SecureLockStage;
using Strings = std::vector<std::string>;

const std::string kBusy = "org.freedesktop.UDisks2.Error.DeviceBusy";
const std::string kFailed = "org.freedesktop.UDisks2.Error.Failed";

bool is_pending(const SecureLockReport& report) {
    return report.stage == SecureLockStage::Pending;
}

// A descriptor standing in for the IDE's pidfd: the fake ender never uses it.
struct StandIn {
    StandIn() : fd(::open("/dev/null", O_RDONLY | O_CLOEXEC)) {}
    ~StandIn() { ::close(fd); }
    const int fd;
};

class SecureLockWaitTest : public guard_test::LockTest {};

// A Lock refused for another reason than busy after a polite unmount (R2-1): each run of the Lock
// waits and counts; past kLockStarts runs the lock waits as after a forced unmount (Pending with
// udisks' words, tried again now and then), never ends Failed and never spins. A Lock that times
// out (an empty error name: each Lock answered only after the client stopped waiting) is the same.
class SecureLockRefusalTest
    : public guard_test::LockTest,
      public testing::WithParamInterface<std::pair<const char*, const char*>> {};

TEST_P(SecureLockRefusalTest, ALockRefusedAfterAPoliteUnmountWaitsTellsAndNeverSpins) {
    const std::string name = GetParam().first;
    for (int i = 0; i < vermilion::kLockStarts + 3; ++i) {
        fake_->fail_next("Encrypted.Lock", name.empty() ? kFailed : name, GetParam().second);
    }
    vermilion::SecureLockServices udisks = services();
    std::shared_ptr<std::function<void()>> late;
    if (name.empty()) {
        udisks.udisks = client_->with_timeout(150);
        late = std::make_shared<std::function<void()>>();
        *late = [this, again = std::weak_ptr<std::function<void()>>(late)] {
            g_usleep(300 * 1000);
            if (const auto next = again.lock()) {
                fake_->before_next("Encrypted.Lock", *next);
            }
        };
        fake_->before_next("Encrypted.Lock", *late);
    }
    vermilion::SecureLock lock(request(), std::move(udisks), tools_->tools(),
                               guard_test::kShortTimes);
    const auto reports = run(lock, is_pending);
    ASSERT_FALSE(reports.empty());
    EXPECT_EQ(reports.back().stage, SecureLockStage::Pending);
    EXPECT_FALSE(reports.back().done);
    EXPECT_NE(reports.back().causes & vermilion::kLockRefused, 0u);
    EXPECT_EQ(reports.back().message.rfind("Could not lock the encrypted project: ", 0), 0u)
        << reports.back().message;
    const std::size_t locks = calls_on(container_.loop).size();
    EXPECT_LE(locks, static_cast<std::size_t>(vermilion::kLockStarts + 1));
    guard_test::iterate_for(300); // nothing ends, and unseen_retry_ms is long: no other Lock
    EXPECT_EQ(calls_on(container_.loop).size(), locks);
}

INSTANTIATE_TEST_SUITE_P(
    Refusals, SecureLockRefusalTest,
    testing::Values(std::make_pair(kFailed.c_str(), "Error locking /dev/dm-0 (/dev/loop0): Failed "
                                                    "to deactivate device: Invalid argument"),
                    std::make_pair("org.freedesktop.UDisks2.Error.NotAuthorizedCanObtain",
                                   "Not authorized"),
                    std::make_pair("", "Error locking /dev/dm-0: answered too late")));

// The drive is unmounted politely, its Lock refused, and udisks stops answering before the lock can
// look again: what it knows of the unmount stands, so it waits (Pending) and never ends Failed, and
// it locks once udisks answers (R3-1, R3-7's N1).
TEST_F(SecureLockWaitTest, AnUnmountedDriveNeverEndsFailedWhileUdisksDoesNotAnswer) {
    vermilion::SecureLockServices udisks = services();
    udisks.udisks = client_->with_timeout(100);
    const auto go = std::make_shared<std::atomic<bool>>(false);
    fake_->fail_next("Encrypted.Lock", kFailed, "Error locking /dev/dm-0: Invalid argument");
    fake_->before_next("Encrypted.Lock", [go] { // udisks hangs from its first Lock on
        while (!*go) {
            g_usleep(1000);
        }
    });
    vermilion::SecureLockTimes times = guard_test::kShortTimes;
    times.unseen_retry_ms = 100;
    vermilion::SecureLock lock(request(), std::move(udisks), tools_->tools(), times);
    const auto reports = run(lock, [](const SecureLockReport& report) {
        return is_pending(report) || report.stage == SecureLockStage::Failed;
    });
    *go = true;
    ASSERT_FALSE(reports.empty());
    EXPECT_EQ(reports.back().stage, SecureLockStage::Pending) << reports.back().message;
    EXPECT_FALSE(reports.back().done);
    EXPECT_TRUE(guard_test::iterate_until([&lock] { return lock.report().locked; }, 10000));
    EXPECT_FALSE(fake_->has(container_.cleartext));
}

// A lock that runs when sleep comes is hurried (R2-6): the steps from then on (here from its
// start's second round) go as at sleep: no more rounds, the forced unmount, then the IDE's end,
// and the sleep's grace for its looks.
TEST_F(SecureLockWaitTest, AHurriedLockGoesAsAtSleepFromThen) {
    const vermilion::DriveUsers stubborn = fake_scan({fake_user(4000002, "stubborn")});
    tools_->set_scans({stubborn});
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    StandIn ide;
    auto idle = request();
    idle.ide = ide_process(4000009, ide.fd, false);
    const auto lock = lock_of(idle);
    vermilion::SecureLock* hurried = lock.get();
    tools_->set_slow_endings([hurried] { hurried->hurry(); }); // sleep comes in the first ending
    std::size_t endings_when_pending = 0;
    run(*lock, [&](const SecureLockReport& report) {
        endings_when_pending = tools_->ended().size();
        return is_pending(report);
    });
    EXPECT_EQ(endings_when_pending, 2u); // one round at the start (begun idle), one at the look
    EXPECT_EQ(tools_->ide_endings(), std::vector<int>{vermilion::kSleepEndGraceMs});
    const Strings calls = calls_on(container_.cleartext);
    EXPECT_NE(std::find(calls.begin(), calls.end(), "Filesystem.Unmount force"), calls.end());
    ASSERT_GE(tools_->graces().size(), 2u);
    EXPECT_EQ(tools_->graces()[0], vermilion::kEndGraceMs);
    EXPECT_EQ(tools_->graces()[1], vermilion::kSleepEndGraceMs);
}

// S3b-4: who ends an IDE that did not answer while it holds the drive, on each road on which a lock
// waits. The IDE is never found by the scan (it is not dumpable): the drive only stays busy.
class SilentIdeTest : public guard_test::LockTest {
protected:
    // A lock for `reason` of an IDE that did not answer, its pidfd standing in.
    vermilion::LockRequest silent(vermilion::LockReason reason) const {
        vermilion::LockRequest made = request(reason);
        made.ide = ide_process(4000009, ide_.fd, false);
        return made;
    }
    void lock_is_busy(int times) {
        for (int i = 0; i < times; ++i) {
            fake_->fail_next("Encrypted.Lock", kFailed,
                             "Error locking /dev/dm-0: Device or resource busy");
        }
    }
    bool locks(vermilion::SecureLock& lock) {
        return guard_test::iterate_until([&lock] { return lock.report().locked; }, 10000);
    }
    StandIn ide_;
};

// At sleep: the forced unmount first, then the IDE's end with the sleep's grace, then the Lock.
TEST_F(SilentIdeTest, IsEndedAtSleepOnceTheDriveIsUnmountedByForce) {
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    std::size_t unmounts_before_its_end = 0;
    vermilion::LockTools tools = tools_->tools();
    tools.end_ide = [&, end = tools.end_ide](int pidfd, int grace_ms) {
        unmounts_before_its_end = calls_on(container_.cleartext).size();
        return end(pidfd, grace_ms);
    };
    vermilion::SecureLock lock(silent(vermilion::LockReason::Sleep), services(), tools,
                               guard_test::kShortTimes);
    lock.start([](const SecureLockReport&) {});
    EXPECT_TRUE(locks(lock));
    EXPECT_EQ(unmounts_before_its_end, 2u);
    EXPECT_EQ(tools_->ide_endings(), std::vector<int>{vermilion::kSleepEndGraceMs});
}

// A lock that waits because the Lock stays busy, though the unmount went well: the first look with
// no program to end ends the IDE, once, whatever the reason.
TEST_F(SilentIdeTest, IsEndedByALockThatWaitsForTheDrive) {
    for (const auto reason : {vermilion::LockReason::Idle, vermilion::LockReason::Shutdown}) {
        lock_is_busy(2);
        const auto lock = lock_of(silent(reason));
        const std::size_t before = tools_->ide_endings().size();
        lock->start([](const SecureLockReport&) {});
        EXPECT_TRUE(locks(*lock));
        EXPECT_EQ(tools_->ide_endings().size(), before + 1);
        container_ = unlocked_again();
    }
}

// Its answer comes late, while the lock waits: it is spared.
TEST_F(SilentIdeTest, IsSparedWhenItAnswersBeforeItIsEnded) {
    lock_is_busy(1000);
    const auto asked = silent(vermilion::LockReason::Sleep);
    const auto lock = lock_of(asked);
    asked.ide->spoke();
    run(*lock, is_pending);
    guard_test::iterate_for(300); // several looks
    EXPECT_TRUE(tools_->ide_endings().empty());
}

// udisks away is no drive that is held: the IDE is not ended for it.
TEST_F(SilentIdeTest, IsNotEndedBecauseUdisksIsAway) {
    fake_->before_next("Filesystem.Unmount", [this] { fake_->drop_name(); }); // answered, then away
    const auto lock = lock_of(silent(vermilion::LockReason::Idle));
    ASSERT_TRUE(is_pending(run(*lock, is_pending).back()));
    guard_test::iterate_for(300);
    EXPECT_TRUE(tools_->ide_endings().empty());
}

// An IDE that unregistered with the project open was asked nothing: it has a while to let go of the
// drive, then it is ended like any program that holds it.
TEST_F(SilentIdeTest, OneThatLeftHasAWhileToLetGo) {
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    lock_is_busy(2);
    auto left = silent(vermilion::LockReason::Idle);
    vermilion::SecureLock lock(left, services(), tools_->tools(), guard_test::kShortTimes);
    const gint64 start = g_get_monotonic_time();
    left.ide->left(); // 500 ms from now
    gint64 ended = 0;
    lock.start([](const SecureLockReport&) {});
    EXPECT_TRUE(guard_test::iterate_until(
        [&] {
            ended = g_get_monotonic_time();
            return !tools_->ide_endings().empty();
        },
        10000));
    EXPECT_GE(ended - start, 500 * 1000);
    EXPECT_TRUE(locks(lock));
}

// The lock's steps run on a pool of their own: GTask's pool full of held work (a peer's
// ContainerOpened checks, say) holds no lock back (R2-4).
TEST_F(SecureLockWaitTest, LocksWhileEveryOtherWorkerIsHeld) {
    const auto release = std::make_shared<std::atomic<bool>>(false);
    const auto ended = std::make_shared<int>(0);
    constexpr int kHeld = 64;
    for (int i = 0; i < kHeld; ++i) {
        vermilion::run_on_worker(
            [release] {
                while (!*release) {
                    g_usleep(1000);
                }
            },
            [ended] { ++*ended; });
    }
    const auto lock = lock_of(request());
    const gint64 start = g_get_monotonic_time();
    bool locked = false;
    lock->start([&locked](const SecureLockReport& report) { locked = locked || report.locked; });
    EXPECT_TRUE(guard_test::iterate_until([&locked] { return locked; }, 3000));
    EXPECT_LT(g_get_monotonic_time() - start, 2000 * 1000);
    *release = true;
    EXPECT_TRUE(guard_test::iterate_until([&ended] { return *ended == kHeld; }, 10000));
}

// Each start after a refusal waits watch_ms, so a refusal that passes has time to (R3-18's N2).
TEST_F(SecureLockWaitTest, TheStartsAfterARefusalAreSpacedOut) {
    for (int i = 0; i < 2; ++i) {
        fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    }
    vermilion::SecureLockTimes times = guard_test::kShortTimes;
    times.watch_ms = 300;
    vermilion::SecureLock lock(request(), services(), tools_->tools(), times);
    const gint64 start = g_get_monotonic_time();
    run(lock, [](const SecureLockReport& report) { return report.locked; });
    EXPECT_TRUE(lock.report().locked);
    EXPECT_GE(g_get_monotonic_time() - start, 2 * 300 * 1000);
    EXPECT_EQ(calls_on(container_.cleartext).size(), 3u);
}

// The start's first look at udisks fails, and the next finds the drive unmounted but unlocked: its
// holders are looked for by its device all the same, and the one that can be ended is (R3-11).
TEST_F(SecureLockWaitTest, ADriveFoundUnmountedByTheSecondLookHasItsHoldersEnded) {
    ASSERT_TRUE(client_->unmount(container_.cleartext).is_ok());
    tools_->set_scans({fake_scan({fake_user(4000002, "holder")}), fake_scan({})});
    for (int i = 0; i < 2; ++i) { // busy while it holds the drive
        fake_->fail_next("Encrypted.Lock", kFailed,
                         "Error locking /dev/dm-0: Device or resource busy");
    }
    vermilion::SecureLockServices udisks = services();
    udisks.udisks = client_->with_timeout(500);
    hold_udisks();
    vermilion::SecureLock lock(request(), std::move(udisks), tools_->tools(),
                               guard_test::kShortTimes);
    lock.start([](const SecureLockReport&) {});
    guard_test::iterate_for(600); // the first look has timed out
    release_udisks();
    EXPECT_TRUE(guard_test::iterate_until([&lock] { return lock.report().locked; }, 10000));
    EXPECT_EQ(tools_->ended(), (std::vector<std::vector<pid_t>>{{4000002}}));
}

// A start that takes long because it ends programs, each with its grace, is not silent: nothing is
// told of a drive that does not answer (R3-10).
TEST_F(SecureLockWaitTest, EndingProgramsForLongIsNotSilence) {
    const vermilion::DriveUsers stubborn = fake_scan({fake_user(4000002, "stubborn")});
    tools_->set_scans({stubborn, stubborn, stubborn, stubborn, stubborn, stubborn, fake_scan({})});
    vermilion::LockTools tools = tools_->tools();
    tools.end_users = [](const std::vector<vermilion::DriveUser>&, int) {
        g_usleep(400 * 1000);
        return vermilion::EndReport{};
    };
    vermilion::SecureLockTimes times = guard_test::kShortTimes;
    times.rounds = 6;
    times.step_watch_ms = 1800; // less than the start's 2.4 s, far more than one ending
    vermilion::SecureLock lock(request(), services(), tools, times);
    for (const SecureLockReport& report : run(lock)) {
        EXPECT_NE(report.stage, SecureLockStage::Pending) << report.message;
    }
    EXPECT_TRUE(lock.report().locked);
}

// A login check's lock waits for a holder it cannot end while the container's file, or a folder
// above it, is renamed and udisks shows the new name: it still locks the drive, and never tells it
// locked because the name is gone (R3-6).
TEST_F(SecureLockWaitTest, AWaitingLockOfARenamedContainerLocksIt) {
    auto found = request(vermilion::LockReason::LoginCheck);
    found.container.device = found.container.inode = 0; // as the login check gives it
    tools_->set_scans({fake_scan({fake_user(4000003, "gnome-shell")})});
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    const auto lock = lock_of(found);
    ASSERT_TRUE(is_pending(run(*lock, is_pending).back()));
    fake_->set_property(container_.loop, "Loop", "BackingFile",
                        g_variant_new_bytestring(at("moved/0f3a7c1e.madder").c_str()));
    tools_->set_scans({fake_scan({})}); // the holder lets go
    EXPECT_TRUE(guard_test::iterate_until([&lock] { return lock->report().locked; }, 10000));
    EXPECT_FALSE(fake_->has(container_.cleartext));
}

// A step that hangs (udisks or the drive's file system does not answer: a container on a network
// share that is gone) is told after step_watch_ms: Pending, "does not answer"; its result is still
// taken when it comes (R2-7).
TEST_F(SecureLockWaitTest, TellsTheIdeWhenAStepDoesNotAnswerAndGoesOnWhenItDoes) {
    vermilion::SecureLockTimes times = guard_test::kShortTimes;
    times.step_watch_ms = 200;
    hold_udisks();
    vermilion::SecureLock lock(request(), services(), tools_->tools(), times);
    const auto waiting = run(lock, is_pending);
    ASSERT_FALSE(waiting.empty());
    EXPECT_EQ(waiting.back().stage, SecureLockStage::Pending);
    EXPECT_NE(waiting.back().causes & vermilion::kHeldSilent, 0u);
    EXPECT_NE(waiting.back().message.find("the encrypted project's drive does not answer"),
              std::string::npos)
        << waiting.back().message;
    release_udisks();
    EXPECT_TRUE(guard_test::iterate_until([&lock] { return lock.report().locked; }, 10000));
}

} // namespace
