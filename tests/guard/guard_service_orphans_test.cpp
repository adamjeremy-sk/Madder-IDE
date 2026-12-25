// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service end to end, about unlocked projects that no IDE would lock: a lock
// with no IDE that udisks refuses is tried again until the drive is locked, also when udisks is
// away or the computer is about to sleep, and one whose project an IDE has opened is told to it.

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

const std::string kNotAuthorized = "org.freedesktop.UDisks2.Error.NotAuthorized";

class OrphanTest : public ServiceTest {
protected:
    // udisks refuses the Unmounts of a lock's first kLockStarts starts: it ends Failed.
    void refuse_one_lock() {
        for (int i = 0; i < vermilion::kLockStarts; ++i) {
            fake_->fail_next("Filesystem.Unmount", kNotAuthorized, "no");
        }
    }
    // Waits until udisks has refused them all.
    bool refused_once() {
        return iterate_until([this] { return unmounts() == vermilion::kLockStarts; }, 10000);
    }
    void meet_another_opening(bool same_devices);
};

// The login check's lock (a crashed IDE's is the same) that udisks refuses kLockStarts times: no
// IDE hears of it, so the guard tries again until the drive is locked (R3-1).
TEST_F(OrphanTest, AFailedLockWithNoIdeIsTriedAgainUntilTheDriveIsLocked) {
    setup_.times.lock.unseen_retry_ms = 200;
    refuse_one_lock();
    start_service();
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    EXPECT_EQ(unmounts(), vermilion::kLockStarts + 1);
    EXPECT_TRUE(iterate_until([this] { return service_->lock_jobs() == 0; }, 10000));
}

// The same while udisks is away for many of those starts.
TEST_F(OrphanTest, ALockWithNoIdeGoesOnOnceUdisksComesBack) {
    setup_.times.lock.unseen_retry_ms = 100;
    fake_->fail_next("Filesystem.Unmount", kNotAuthorized, "no");
    fake_->before_next("Filesystem.Unmount", [this] { fake_->drop_name(); });
    start_service();
    ASSERT_TRUE(iterate_until([this] { return unmounts() == 1; }, 10000));
    iterate_for(1000); // several times its kLockStarts starts, each without an answer
    EXPECT_EQ(service_->lock_jobs(), 1u);
    fake_->take_name();
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
}

// A login check that cannot ask udisks does not know what is unlocked: it is made again.
TEST_F(OrphanTest, ALoginCheckThatCannotAskUdisksIsMadeAgain) {
    setup_.times.lock.unseen_retry_ms = 100;
    fake_->drop_name();
    start_service();
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() >= 2; }, 10000));
    EXPECT_FALSE(locked_by_udisks());
    fake_->take_name();
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
}

// An IDE's lock that fails once the IDE has gone is nobody's: tried again too.
TEST_F(OrphanTest, AFailedLockWhoseIdeHasGoneIsTriedAgain) {
    setup_.times.login_grace_ms = 60000; // no login check
    setup_.times.lock.unseen_retry_ms = 200;
    refuse_one_lock();
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("lock_now idle", 10000));
    client_->unregister(); // after its answer, which starts the lock
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    EXPECT_EQ(service_->registrations(), 0u);
}

// The computer is about to sleep while such a lock waits for its next start (far off here): it is
// started at once, and the delay lock goes only once the project is locked.
TEST_F(OrphanTest, AFailedLockThatWaitsGoesAtOnceWhenSleepComes) {
    refuse_one_lock();
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    ASSERT_TRUE(refused_once());
    iterate_for(300); // its last refusal has been looked into: it waits
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 0; }, 10000));
    EXPECT_TRUE(locked_by_udisks());
}

// The same when it fails only while the computer prepares to sleep: logind still waits a little, so
// it is tried again at once.
TEST_F(OrphanTest, ALockThatFailsWhileTheComputerPreparesToSleepIsTriedAgainAtOnce) {
    refuse_one_lock();
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() == 1; }, 5000));
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 0; }, 10000));
    EXPECT_TRUE(locked_by_udisks());
}

// An IDE opens the project while its failed lock waits: the lock is given up, and the IDE's
// schedule watches the project.
TEST_F(OrphanTest, AnIdeThatOpensAProjectWhoseFailedLockWaitsKeepsIt) {
    setup_.times.schedule_speed = 10; // no idle lock meanwhile
    setup_.times.lock.unseen_retry_ms = 1000;
    refuse_one_lock();
    start_service();
    ASSERT_TRUE(refused_once());
    start_ide();
    open_container();
    EXPECT_TRUE(iterate_until([this] { return service_->lock_jobs() == 0; }, 500));
    iterate_for(1500); // past the lock's next start
    EXPECT_FALSE(locked_by_udisks());
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

// The same when the person has locked the drive elsewhere meanwhile, so that what is open is
// another opening of the project, on other devices or on the same ones: the old lock's next start
// finds its own opening gone and touches nothing (R4-1).
void OrphanTest::meet_another_opening(bool same_devices) {
    fake_udisks::Script script;
    script.mount_point = mount_;
    script.reuse_numbers = same_devices;
    fake_->set_script(script);
    const vermilion::GuardContainer old = container_;
    setup_.times.lock.unseen_retry_ms = 1000;
    refuse_one_lock();
    start_service();
    ASSERT_TRUE(refused_once());
    iterate_for(300); // its last refusal has been looked into: it waits
    ASSERT_TRUE(LockTest::client_->unmount(container_.cleartext).is_ok());
    ASSERT_TRUE(LockTest::client_->lock(container_.loop).is_ok());
    container_ = unlocked_again();
    ASSERT_EQ(container_.loop == old.loop && container_.cleartext == old.cleartext, same_devices);
    tools_->set_scans({fake_scan({fake_user(7009, "make", makedev(252, 1))}), fake_scan({})});
    mark_calls();
    ASSERT_TRUE(iterate_until([this] { return service_->lock_jobs() == 0; }, 5000));
    iterate_for(100);
    EXPECT_FALSE(locked_by_udisks());
    EXPECT_EQ(cleartext_calls(), std::vector<std::string>{});
    EXPECT_TRUE(tools_->ended().empty());
}

TEST_F(OrphanTest, AFailedLocksNextStartLeavesAnotherOpeningAlone) {
    meet_another_opening(false);
}

TEST_F(OrphanTest, AFailedLocksNextStartLeavesAnotherOpeningOnTheSameDevicesAlone) {
    meet_another_opening(true);
}

// An IDE opens the project while a failed lock is made again and again for sleep: the lock is given
// up to the IDE, whose own is waited for then and no other (R4-7).
TEST_F(OrphanTest, ALockGivenUpToAnIdeHoldsNoDelayLock) {
    const auto go = std::make_shared<std::atomic<bool>>(false);
    setup_.tools.check_container = [go, check = setup_.tools.check_container](
                                       const vermilion::GuardContainer& container,
                                       const vermilion::UdisksClient& udisks, uid_t uid) {
        while (!*go) {
            g_usleep(1000);
        }
        return check(container, udisks, uid);
    };
    setup_.times.schedule_speed = 10;
    setup_.times.lock.watch_ms = 600; // between the starts, and before the lock is made again
    refuse_one_lock();
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    ASSERT_TRUE(iterate_until([this] { return unmounts() == 1; }, 5000));
    start_ide();
    ASSERT_TRUE(client_->container_opened(container_));
    ASSERT_TRUE(iterate_until([this] { return service_->opening() == 1; }, 5000));
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(refused_once());
    iterate_for(200); // its last refusal has been looked into: it waits
    *go = true;
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 0; }, 2000));
}

// A lock with no IDE that waits says so in the guard's log and to every IDE, one that is there and
// one that comes, and then that it locked (R4-5).
TEST_F(OrphanTest, ALockWithNoIdeThatWaitsIsLoggedAndToldToTheIdesThatAreThere) {
    std::string log;
    const GLogFunc before = g_log_set_default_handler(
        [](const char*, GLogLevelFlags, const char* message, gpointer data) {
            static_cast<std::string*>(data)->append(message).append("\n");
        },
        &log);
    setup_.times.login_recheck_ms = 0;
    tools_->set_scans({fake_scan({fake_user(7002, "Xorg")})});
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    start_service();
    const std::string words = "The encrypted project is not locked yet. Part of your desktop "
                              "session (Xorg) is still using it.";
    EXPECT_TRUE(iterate_until(
        [&] {
            return log.find("The container 0f3a7c1e is not locked: " + words) != std::string::npos;
        },
        10000));
    start_ide(); // it comes while the lock waits
    EXPECT_TRUE(wait_for("locked 0f3a7c1e no " + words, 5000));
    log_.clear();
    tools_->set_scans({fake_scan({fake_user(7003, "stubborn", makedev(252, 0))}, 1)});
    EXPECT_TRUE(wait_for("locked 0f3a7c1e no The encrypted project is not locked yet. A program",
                         5000)); // the words change while it is there
    tools_->set_scans({});
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 5000));
    EXPECT_TRUE(locked_by_udisks());
    g_log_set_default_handler(before, nullptr);
    EXPECT_EQ(log.find(root_), std::string::npos) << log;
}

// What that lock left alone is unlocked with nobody watching it: a login check comes for it.
TEST_F(OrphanTest, ALockWhoseOpeningHasGoneAsksForALoginCheck) {
    setup_.times.login_recheck_ms = 300;
    meet_another_opening(false);
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 5000));
}

// A ContainerOpened the guard refuses (here its facts are wrong), whose IDE does not lock it: the
// project is unlocked and nobody watches it, so a login check comes for it (R3-2).
TEST_F(OrphanTest, AProjectWhoseOpeningWasRefusedIsLockedWhenItsIdeDoesNot) {
    setup_.times.login_grace_ms = 60000; // not the first login check
    setup_.times.login_recheck_ms = 100;
    start_service();
    start_ide();
    vermilion::GuardContainer wrong = container_;
    wrong.inode += 1;
    ASSERT_TRUE(client_->container_opened(wrong));
    ASSERT_TRUE(wait_for("refused 0f3a7c1e", 5000));
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
}

// The first of a registration's checks hangs (its container on a dying disk): the next waits for
// it only for a while, then is checked and watched (R3-8).
TEST_F(OrphanTest, ACheckThatHangsHoldsTheNextOnlyForAWhile) {
    setup_.times.schedule_speed = 10;
    setup_.times.login_grace_ms = 60000;
    setup_.times.login_find_ms = 200;
    tools_->hold_checks(1);
    start_service();
    start_ide();
    vermilion::GuardContainer hung = container_;
    hung.digits = "2b3c4d5e";
    hung.file = at("2b3c4d5e.madder");
    ASSERT_TRUE(client_->container_opened(hung));
    open_container();
    EXPECT_EQ(service_->opening(), 1u); // the hung one
    tools_->release();
    EXPECT_TRUE(iterate_until([this] { return service_->opening() == 0; }, 5000));
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

// The IDE goes while its checks wait: what it was opening is nobody's then, so a login check locks
// it, though the check goes on (R3-8).
TEST_F(OrphanTest, AProjectBeingCheckedIsNobodysOnceItsIdeHasGone) {
    setup_.times.login_grace_ms = 60000;
    setup_.times.login_recheck_ms = 100;
    tools_->hold_checks(1);
    start_service();
    start_ide();
    ASSERT_TRUE(client_->container_opened(container_));
    ASSERT_TRUE(iterate_until([this] { return service_->opening() == 1; }, 5000));
    client_->unregister();
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    EXPECT_EQ(service_->opening(), 1u);
}

// An IDE that says it closed the project and leaves it unlocked (its own lock failed): the same.
TEST_F(OrphanTest, AProjectItsIdeClosedAndLeftUnlockedIsLocked) {
    setup_.times.schedule_speed = 10;
    setup_.times.login_grace_ms = 60000;
    setup_.times.login_recheck_ms = 100;
    start_service();
    start_ide();
    open_container();
    client_->container_closed(container_.digits);
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    EXPECT_EQ(service_->registrations(), 1u);
}

// An IDE that ends after it unlocked a project, before it could tell the guard: the same.
TEST_F(OrphanTest, AProjectItsIdeNeverToldOfIsLockedOnceTheIdeHasGone) {
    setup_.times.login_grace_ms = 60000;
    setup_.times.login_recheck_ms = 100;
    start_service();
    start_ide();
    client_->unregister();
    ASSERT_TRUE(iterate_until([this] { return service_->registrations() == 0; }, 5000));
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
}

} // namespace
} // namespace guard_test
