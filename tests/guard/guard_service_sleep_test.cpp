// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service end to end, about what happens while the computer prepares to sleep
// or shut down: a project whose ContainerOpened is still being checked, one that nobody claims, and
// locks that start then.

#include <gtest/gtest.h>
#include <unistd.h>

#include <atomic>
#include <string>
#include <vector>

#include "project/guard_settings.h"
#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

class SleepTest : public ServiceTest {
protected:
    // The service and an IDE, the delay lock held, no login check and no idle lock meanwhile.
    void start_all() {
        setup_.times.schedule_speed = 10;
        setup_.times.login_grace_ms = 60000;
        start_service();
        ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
        start_ide();
    }
    // The IDE says it opened the container, and its check waits: udisks does not answer until
    // release_udisks().
    void open_with_a_held_check() {
        hold_udisks();
        ASSERT_TRUE(client_->container_opened(container_));
        ASSERT_TRUE(iterate_until([this] { return service_->opening() == 1; }, 5000));
    }
    // The container locked by another program: nothing is unlocked.
    void lock_elsewhere() {
        ASSERT_TRUE(LockTest::client_->unmount(container_.cleartext).is_ok());
        ASSERT_TRUE(LockTest::client_->lock(container_.loop).is_ok());
    }
    bool delay_lock_gone(int ms = 10000) {
        return iterate_until([this] { return logind_->open_locks("sleep") == 0; }, ms);
    }
};

// Sleep waits for the check still out, and locks what it passes (R3-2).
TEST_F(SleepTest, WaitsForAContainerBeingCheckedAndLocksIt) {
    setup_.times.sleep_unknown_ms = 10000; // far more than the test takes
    start_all();
    open_with_a_held_check();
    logind_->prepare("PrepareForSleep", true);
    EXPECT_FALSE(delay_lock_gone(200));
    release_udisks();
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
    EXPECT_TRUE(logged("lock_now sleep"));
}

// What nobody claims is asked for at once when sleep comes, whatever login check is due, and is
// locked before the delay lock goes (R4-2): here an IDE went with a project unlocked that it had
// not told of.
TEST_F(SleepTest, LocksWhatAnIdeThatWentHadNotToldOf) {
    start_all();
    client_->unregister();
    ASSERT_TRUE(iterate_until([this] { return service_->registrations() == 0; }, 5000));
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
}

// An opening that the guard refused, its IDE still there.
TEST_F(SleepTest, LocksAProjectWhoseOpeningWasRefused) {
    start_all();
    vermilion::GuardContainer wrong = container_;
    wrong.inode += 1;
    ASSERT_TRUE(client_->container_opened(wrong));
    ASSERT_TRUE(wait_for("refused 0f3a7c1e", 5000));
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
}

// The same when it is refused only while the computer prepares, after that check: another comes.
TEST_F(SleepTest, LocksAProjectWhoseOpeningIsRefusedMeanwhile) {
    setup_.times.sleep_unknown_ms = 10000;
    const auto go = std::make_shared<std::atomic<bool>>(false);
    setup_.tools.check_container = [go](const auto&, const auto&, uid_t) {
        while (!*go) {
            g_usleep(1000);
        }
        return vermilion::Status::err({"no"});
    };
    using Found = vermilion::UdisksResult<std::vector<vermilion::GuardContainer>>;
    setup_.tools.find_unlocked =
        [go, find = setup_.tools.find_unlocked](const vermilion::UdisksClient& udisks, uid_t uid) {
            return *go ? find(udisks, uid) : Found(std::vector<vermilion::GuardContainer>());
        };
    start_all();
    ASSERT_TRUE(client_->container_opened(container_));
    ASSERT_TRUE(iterate_until([this] { return service_->opening() == 1; }, 5000));
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() == 1; }, 5000));
    EXPECT_FALSE(delay_lock_gone(200));
    *go = true;
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
}

// A guard that has just started, its first login check still to come.
TEST_F(SleepTest, LocksWhatIsOpenWithinTheGraceOfAGuardRestart) {
    setup_.times.login_grace_ms = 60000;
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
}

// A find that is out when sleep comes, on a udisks that is slow for it, is not waited for: another
// is made at once. One made then is waited for, and what it finds is locked though an IDE is there
// (R4-6), but not for longer than sleep's time.
TEST_F(SleepTest, WaitsForTheFindItMakesAndNotForAnOlderOne) {
    setup_.times.sleep_unknown_ms = 10000;
    const auto finds = std::make_shared<std::atomic<int>>(0);
    const auto go = std::make_shared<std::atomic<int>>(0); // the finds let go
    setup_.tools.find_unlocked = [finds, go, find = setup_.tools.find_unlocked](const auto& udisks,
                                                                                uid_t uid) {
        const int mine = ++*finds;
        while (*go != mine && *go < 3) {
            g_usleep(1000);
        }
        return find(udisks, uid);
    };
    start_all();
    new_session("c9");
    ASSERT_TRUE(iterate_until([&] { return *finds == 1; }, 5000));
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([&] { return *finds == 2; }, 5000));
    EXPECT_FALSE(delay_lock_gone(200));
    *go = 2;
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
    *go = 3;
}

TEST_F(SleepTest, WaitsForAFindNoLongerThanItsTime) {
    tools_->hold_finds(1);
    start_all();
    logind_->prepare("PrepareForSleep", true);
    EXPECT_TRUE(delay_lock_gone(5000));
}

// udisks is away when sleep comes and back a moment later: asked again at once.
TEST_F(SleepTest, AsksUdisksAgainWhileThereIsTime) {
    setup_.times.sleep_unknown_ms = 10000;
    start_all();
    fake_->drop_name();
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() >= 2; }, 5000));
    fake_->take_name();
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
}

// Longer than for the IDE's answer: a check that takes its time still gets its lock before the
// delay lock goes (S3d-2).
TEST_F(SleepTest, WaitsLongerForACheckThanForAnAnswer) {
    setup_.times.sleep_answer_ms = 100;
    setup_.times.sleep_unknown_ms = 10000;
    start_all();
    open_with_a_held_check();
    logind_->prepare("PrepareForSleep", true);
    EXPECT_FALSE(delay_lock_gone(1000));
    release_udisks();
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
}

// The same when its IDE has gone by then: the lock with no IDE is waited for too.
TEST_F(SleepTest, WaitsForACheckWhoseIdeHasGoneAndLocksIt) {
    setup_.times.sleep_unknown_ms = 10000;
    start_all();
    open_with_a_held_check();
    client_->unregister();
    ASSERT_TRUE(iterate_until([this] { return service_->registrations() == 0; }, 5000));
    logind_->prepare("PrepareForShutdown", true);
    release_udisks();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("shutdown") == 0; }, 10000));
    EXPECT_TRUE(locked_by_udisks());
}

// A check that ends only after its time (sleep_unknown_ms) holds the computer no longer; what it
// passes is locked all the same, before the computer sleeps or after it woke up.
TEST_F(SleepTest, ACheckThatEndsAfterTheDelayLockWentStillLocks) {
    start_all();
    open_with_a_held_check();
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(delay_lock_gone());
    release_udisks();
    EXPECT_TRUE(wait_for("lock_now sleep", 10000));
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_TRUE(locked_by_udisks());
}

TEST_F(SleepTest, ACheckThatEndsAfterTheWakeStillLocks) {
    start_all();
    open_with_a_held_check();
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(delay_lock_gone());
    logind_->prepare("PrepareForSleep", false);
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    release_udisks();
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_TRUE(locked_by_udisks());
}

// A project opened between the delay lock's end and the sleep itself is locked at once; one opened
// after the wake stays open, watched.
TEST_F(SleepTest, AProjectOpenedAsTheComputerGoesToSleepIsLockedAndOneAfterTheWakeIsNot) {
    start_all();
    lock_elsewhere();
    logind_->prepare("PrepareForSleep", true); // nothing is open: the delay lock goes at once
    ASSERT_TRUE(delay_lock_gone());
    container_ = unlocked_again();
    ASSERT_TRUE(client_->container_opened(container_));
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_TRUE(logged("lock_now sleep"));
    logind_->prepare("PrepareForSleep", false);
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    log_.clear();
    container_ = unlocked_again();
    open_container();
    iterate_for(300);
    EXPECT_FALSE(logged("lock_now"));
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

// A lock that starts while the computer prepares to sleep goes as at sleep, whatever its reason:
// here its IDE leaves before it answered. One round of endings with the sleep's grace (R3-3).
TEST_F(SleepTest, ALockThatStartsThenIsHurriedFromItsStart) {
    setup_.times.sleep_answer_ms = 10000; // the IDE's answer does not come in the test
    tools_->set_scans({fake_scan({fake_user(7003, "stubborn")})});
    start_all();
    open_container();
    answer_ = false;
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(wait_for("lock_now sleep", 5000));
    client_->unregister();
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
    EXPECT_EQ(tools_->graces(), std::vector<int>{vermilion::kSleepEndGraceMs});
}

// A lock whose step does not answer has told the IDE so, but unmounted nothing yet: sleep waits for
// it all the same (R3-10).
TEST_F(SleepTest, WaitsForALockThatWasToldAsNotAnswering) {
    setup_.times.lock.step_watch_ms = 200;
    start_all();
    open_container();
    hold_udisks();
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(wait_for("locked 0f3a7c1e no ", 10000));
    EXPECT_FALSE(delay_lock_gone(300));
    release_udisks();
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
}

// A slow computer with many programs: the scan for the drive's holders is cut short again and
// again, and the holder comes last. The delay lock is kept until it was found and ended, and the
// project is locked (S3d-1).
TEST_F(SleepTest, WaitsWhileTheScanForTheHoldersGoesOn) {
    const auto ended = std::make_shared<std::atomic<bool>>(false);
    const auto finder = std::make_shared<vermilion::DriveFinder>(
        [ended](const std::vector<dev_t>&) {
            vermilion::DriveScan scan;
            for (pid_t pid = 1; pid <= 100; ++pid) {
                scan.pids.push_back(pid);
            }
            scan.look = [ended](pid_t pid, const auto&) {
                g_usleep(10 * 1000); // answers, slowly
                vermilion::DriveUsers found;
                if (pid == 100 && !*ended) {
                    found.users.push_back({pid, "vhold", 1, vermilion::kHoldFile});
                }
                return found;
            };
            return vermilion::Result<vermilion::DriveScan>::ok(scan);
        },
        vermilion::DriveFinderTimes{500, 500, 200, 200});
    setup_.tools.find_users = [finder](const auto& devices, bool hurried) {
        return finder->find(devices, hurried);
    };
    setup_.tools.end_users = [ended, end = setup_.tools.end_users](const auto& users, int ms) {
        *ended = true;
        return end(users, ms);
    };
    start_all();
    open_container();
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(delay_lock_gone(20000));
    EXPECT_TRUE(*ended);
    EXPECT_FALSE(fake_->has(container_.cleartext));
}

// A frozen IDE that holds the drive when sleep comes is ended through the pidfd of its
// registration, and the project locks before the delay lock goes (S3b-4).
TEST_F(SleepTest, AFrozenIdeThatHoldsTheDriveIsEnded) {
    start_all();
    open_container();
    answer_ = false;
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(locked_by_udisks());
    EXPECT_EQ(tools_->ide_endings(), std::vector<int>{vermilion::kSleepEndGraceMs});
}

// Its answer comes after its time, while the lock still waits for another program: it is spared
// (S3b-4).
TEST_F(SleepTest, AnIdeThatAnswersLateIsSpared) {
    start_all();
    open_container();
    answer_ = false;
    std::atomic<bool> answered{false};
    tools_->set_slow_endings([&answered] { // the lock's round of endings, before the unmount
        while (!answered) {
            g_usleep(1000);
        }
    });
    tools_->set_scans({fake_scan({fake_user(7003, "stubborn")}), fake_scan({})});
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return tools_->endings_started() == 1; }, 10000));
    client_->answer(last_serial_);
    iterate_for(100); // the guard has taken it
    answered = true;
    ASSERT_TRUE(delay_lock_gone());
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_TRUE(tools_->ide_endings().empty());
}

// While everything an IDE has open is being locked there is nothing to count down to (S3b-5): no
// Countdown comes, and one that shows is cancelled.
TEST_F(SleepTest, NoCountdownWhileAllItsProjectsAreBeingLocked) {
    tools_->set_scans({fake_scan({fake_user(7002, "Xorg")})});
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    setup_.times.login_grace_ms = 60000;
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    start_ide();
    open_container();
    logind_->prepare("PrepareForSleep", true); // before the 1.35 s its countdown takes to come
    ASSERT_TRUE(wait_for("locked 0f3a7c1e no ", 10000));
    log_.clear();
    iterate_for(2500);
    EXPECT_FALSE(logged("countdown"));
    EXPECT_FALSE(logged("lock_now"));
}

// Another reason for a lock then (here the logout, as at a shutdown) asks as the sleep does, with
// its short time for the IDE's answer.
TEST_F(SleepTest, ALogoutWhileTheComputerShutsDownAsksAsTheShutdown) {
    logind_->add_session({"2", static_cast<guint32>(::getuid()), "user", "x11", 0, false}, false);
    logind_->set_session_of(static_cast<guint32>(::getpid()), "2");
    setup_.times.answer_ms = 60000; // far more than the test takes
    start_all();
    iterate_for(100); // logind has named the IDE's session
    answer_ = false;
    lock_elsewhere();
    logind_->prepare("PrepareForShutdown", true);
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("shutdown") == 0; }, 5000));
    container_ = unlocked_again();
    logind_->remove_session("2");
    ASSERT_TRUE(client_->container_opened(container_));
    EXPECT_TRUE(wait_for("lock_now shutdown", 5000));
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
}

} // namespace
} // namespace guard_test
