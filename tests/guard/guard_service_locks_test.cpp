// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service end to end, about its locks: login checks and Locked signals that a
// find or a cleaning that does not end never holds back, and locks that a peer's flood of calls
// never holds back.

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

#include "apps/vermilion-guard/worker_task.h"
#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

class ServiceLocksTest : public ServiceTest {
protected:
    // Sends ContainerOpened for `container` from the IDE's connection `times` times, asking for no
    // answer, then once more: that one's error, or "" when it was taken.
    std::string open_from_ide(const vermilion::GuardContainer& container, int times) {
        vermilion::GuardCall call;
        call.method = vermilion::GuardMethod::ContainerOpened;
        call.id = client_->id();
        call.container = container;
        const vermilion::GuardVariant arguments = vermilion::guard_call_arguments(call);
        for (int i = 0; i < times; ++i) {
            g_dbus_connection_call(ide_bus_, vermilion::kGuardBusName, vermilion::kGuardObjectPath,
                                   vermilion::kGuardInterface, "ContainerOpened", arguments.get(),
                                   nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, nullptr, nullptr);
        }
        struct Outcome {
            bool done = false;
            std::string error;
        } outcome;
        g_dbus_connection_call(
            ide_bus_, vermilion::kGuardBusName, vermilion::kGuardObjectPath,
            vermilion::kGuardInterface, "ContainerOpened", arguments.get(), nullptr,
            G_DBUS_CALL_FLAGS_NONE, 10000, nullptr,
            [](GObject* source, GAsyncResult* result, gpointer data) {
                auto* outcome = static_cast<Outcome*>(data);
                g_autoptr(GError) error = nullptr;
                g_autoptr(GVariant) answer =
                    g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), result, &error);
                if (answer == nullptr) {
                    g_dbus_error_strip_remote_error(error);
                    outcome->error = error->message;
                }
                outcome->done = true;
            },
            &outcome);
        // The call ends (answered or timed out) before this wait does: `outcome` outlives it.
        EXPECT_TRUE(iterate_until([&outcome] { return outcome.done; }, 30000));
        return outcome.error;
    }
    // Another container unlocked on the fake udisks by something other than an IDE: its loop.
    std::string unlocked_elsewhere() {
        const std::string loop = fake_->add_loop(fake_udisks::bytes_of(at("2b3c4d5e.madder")));
        EXPECT_TRUE(LockTest::client_->unlock(loop, fake_udisks::kPassphrase).is_ok());
        return loop;
    }
    // A container the IDE says it opened, which udisks does not show.
    vermilion::GuardContainer bogus() const {
        vermilion::GuardContainer made = container_;
        made.digits = "11112222";
        made.file = at("11112222.madder");
        return made;
    }
    bool lock_asked(const std::string& loop) const {
        const std::vector<std::string> calls = calls_on(loop);
        return std::find(calls.begin(), calls.end(), "Encrypted.Lock") != calls.end();
    }
};

// The first check's cleaning never ends (a thumbnail on a mount that does not answer): the check
// ended all the same, so the next session's check runs and locks what it finds (R2-2).
TEST_F(ServiceLocksTest, ALoginCheckIsNotHeldByItsCleaning) {
    tools_->hold_cleanings();
    start_service();
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() == 1; }, 10000));
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 5000)); // the fixture's
    const std::string other = unlocked_elsewhere();
    new_session("c9");
    EXPECT_TRUE(iterate_until([&] { return lock_asked(other); }, 5000));
    EXPECT_EQ(service_->login_checks(), 2);
}

// The first check's find never ends (udisks does not answer): a check that comes once it has run
// past login_find_ms starts a find of its own, and locks what it finds (R2-2).
TEST_F(ServiceLocksTest, ALoginCheckWhoseFindHangsHoldsNoLaterOne) {
    setup_.times.login_find_ms = 300;
    tools_->hold_finds(1);
    start_service();
    ASSERT_TRUE(iterate_until([this] { return tools_->finds() == 1; }, 10000));
    const gint64 bound = g_get_monotonic_time() + 300 * 1000;
    iterate_until([bound] { return g_get_monotonic_time() > bound; }, 1000);
    new_session("c9");
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 5000));
    EXPECT_EQ(tools_->finds(), 2);
}

// A cleaning that never ends holds no Locked(true), which is told once udisks shows the drive
// locked (R2-2).
TEST_F(ServiceLocksTest, TellsTheLockWhileItsCleaningHangs) {
    tools_->hold_cleanings();
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_TRUE(locked_by_udisks());
    EXPECT_GE(tools_->cleanings(), 1);
}

// A lock whose cleanings have nothing to say is told once, not at each of its reports (R3-18's N3).
TEST_F(ServiceLocksTest, TellsALockOnce) {
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    ASSERT_TRUE(iterate_until([this] { return service_->lock_jobs() == 0; }, 10000));
    iterate_for(100); // a signal sent at its end would have come
    EXPECT_EQ(std::count(log_.begin(), log_.end(), "locked 0f3a7c1e yes "), 1);
}

// A cleaning's words that come after the lock was told are told in another Locked(true).
TEST_F(ServiceLocksTest, TellsTheCleaningsWordsInAnotherLocked) {
    tools_->set_clean_message(vermilion::kRecentNotCleanedMessage);
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(
        wait_for(std::string("locked 0f3a7c1e yes ") + vermilion::kRecentNotCleanedMessage, 10000));
    // The first, with no words, as soon as it was locked.
    EXPECT_NE(std::find(log_.begin(), log_.end(), "locked 0f3a7c1e yes "), log_.end());
}

// The same words when the IDE has the project open again by then: not told, since "locked" would be
// taken for the open project (R3-4).
TEST_F(ServiceLocksTest, ACleaningsLateWordsNeverSayThatAProjectOpenAgainIsLocked) {
    setup_.times.login_grace_ms = 60000;
    setup_.times.schedule_speed = 40; // 5 lock minutes in 7.5 s: no other idle lock meanwhile
    const auto go = std::make_shared<std::atomic<bool>>(false);
    const auto cleaned = std::make_shared<std::atomic<int>>(0);
    setup_.tools.clean = [go, cleaned](const vermilion::TraceWork&, const vermilion::SystemdUser*,
                                       int) {
        while (!*go) {
            g_usleep(1000);
        }
        ++*cleaned;
        return vermilion::TraceReport{0, vermilion::kRecentNotCleanedMessage};
    };
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 20000));
    container_ = unlocked_again();
    client_->activity(); // the person is back
    open_container();
    log_.clear();
    *go = true;
    ASSERT_TRUE(iterate_until([this] { return service_->lock_jobs() == 0; }, 10000));
    iterate_for(100); // a signal sent at its end would have come
    EXPECT_EQ(*cleaned, 2);
    EXPECT_TRUE(log_.empty()) << log_.front();
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

// A lock waits for the session's core while the person locks the drive another way and opens the
// project again: the old lock ends at its next look, since its opening has gone; nothing says that
// the project open again is locked or unmounts it, and it has an idle time and a lock of its own
// (R4-4). So it is also when it has the same devices.
class ReopenedTest : public ServiceLocksTest, public testing::WithParamInterface<bool> {};

TEST_P(ReopenedTest, AWaitingLocksEndLeavesTheProjectOpenedAgainMeanwhileWatched) {
    fake_udisks::Script script;
    script.mount_point = mount_;
    script.reuse_numbers = GetParam();
    fake_->set_script(script);
    setup_.times.login_grace_ms = 60000;
    setup_.times.schedule_speed = 60;  // 5 lock minutes in 5 s
    setup_.times.lock.watch_ms = 1500; // the old lock looks again only after the IDE's opening
    tools_->set_scans({fake_scan({fake_user(7002, "Xorg")})});
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("locked 0f3a7c1e no ", 10000));
    ASSERT_TRUE(LockTest::client_->lock(container_.loop).is_ok()); // the person, elsewhere
    container_ = unlocked_again();
    mark_calls();
    client_->activity();
    log_.clear();
    open_container();
    ASSERT_TRUE(iterate_until([this] { return service_->lock_jobs() == 0; }, 4000));
    EXPECT_EQ(cleartext_calls(), std::vector<std::string>{});
    EXPECT_FALSE(locked_by_udisks());
    EXPECT_FALSE(logged("locked"));
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 10000)); // Xorg holds the old drive only
    EXPECT_TRUE(locked_by_udisks());
    // Told once, after the LockNow of its own lock: never at the old one's end.
    const auto told = std::find(log_.begin(), log_.end(), "locked 0f3a7c1e yes ");
    EXPECT_LT(std::find(log_.begin(), log_.end(), "lock_now idle"), told);
    EXPECT_EQ(std::count(log_.begin(), log_.end(), "locked 0f3a7c1e yes "), 1);
}

INSTANTIATE_TEST_SUITE_P(Devices, ReopenedTest, testing::Bool());

// While an old lock cannot look (its step hangs), the project opened again is no less watched: an
// idle time and sleep lock it, whatever the old one waits for (R4-4).
TEST_F(ServiceLocksTest, AnOldLockThatHangsHidesNoProjectOpenedAgain) {
    setup_.times.login_grace_ms = 60000;
    const auto go = std::make_shared<std::atomic<bool>>(false);
    const auto hung = std::make_shared<std::atomic<bool>>(false);
    setup_.tools.end_users = [go, hung, end = setup_.tools.end_users](const auto& users, int ms) {
        if (!hung->exchange(true)) { // the old lock's
            while (!*go) {
                g_usleep(1000);
            }
        }
        return end(users, ms);
    };
    tools_->set_scans({fake_scan({fake_user(7003, "stubborn")})}); // on the old drive only
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(iterate_until([&] { return hung->load(); }, 10000));
    ASSERT_TRUE(LockTest::client_->unmount(container_.cleartext).is_ok());
    ASSERT_TRUE(LockTest::client_->lock(container_.loop).is_ok());
    container_ = unlocked_again();
    client_->activity();
    log_.clear();
    open_container();
    EXPECT_TRUE(wait_for("lock_now idle", 10000));
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_TRUE(locked_by_udisks());
    *go = true;
}

// A registered peer that floods ContainerOpened holds no lock back: its checks wait one at a time,
// at most kMostContainersOfAnIde of them (the rest refused at once), and the lock's steps run on a
// pool of their own (R2-4).
TEST_F(ServiceLocksTest, AFloodOfContainerOpenedHoldsNoLockBack) {
    start_service();
    start_ide();
    open_container();
    const gint64 opened = g_get_monotonic_time();
    open_from_ide(bogus(), 20000);
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 30000));
    const gint64 locked_ms = (g_get_monotonic_time() - opened) / 1000;
    std::printf("the lock came %lld ms after the opening\n", static_cast<long long>(locked_ms));
    // 1.5 s on the schedule's clock and about 1 s to take the flood in (2.8 s typical, 4.4 s at
    // most in 100 runs beside builds, 8.8 s with four of these programs and two virtual machines at
    // once); without the fix about 25 s on a computer that does nothing else.
    EXPECT_LT(locked_ms, 15000);
}

// While udisks does not answer, a registration's checks wait behind the first: with the one it
// has open, 16 in all; the next ContainerOpened is refused at once (R2-4).
TEST_F(ServiceLocksTest, ARegistrationsChecksWaitOneAtATimeAtMostSixteen) {
    setup_.times.schedule_speed = 10; // no idle lock meanwhile
    start_service();
    start_ide();
    open_container();
    hold_udisks();
    EXPECT_EQ(open_from_ide(bogus(), 20),
              "Refused the guard's call ContainerOpened: 16 encrypted projects are open in this "
              "IDE, the most there may be");
    EXPECT_EQ(service_->opening(), vermilion::kMostContainersOfAnIde - 1);
    release_udisks();
    EXPECT_TRUE(iterate_until([this] { return service_->opening() == 0; }, 10000));
}

// An idle lock that runs when sleep comes is hurried, so it fits logind's wait: here its start
// stops after the round it was in (whose grace the stubborn program uses whole) and unmounts by
// force, and the delay lock goes (R2-6).
TEST_F(ServiceLocksTest, HurriesALockThatRunsWhenSleepComes) {
    setup_.times.login_grace_ms = 60000;
    tools_->set_scans({fake_scan({fake_user(7003, "stubborn")})});
    tools_->set_slow_endings(nullptr);
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    start_ide();
    open_container();
    ASSERT_TRUE(iterate_until([this] { return tools_->endings_started() == 1; }, 10000));
    const gint64 start = g_get_monotonic_time();
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 0; }, 15000));
    // The rest of that round (3 s at most), the forced unmount and one look (the sleep's 1 s):
    // not two starts of 3 rounds of 3 s and a look of 3 s (about 12 s).
    EXPECT_LT(g_get_monotonic_time() - start, 6000 * 1000);
    EXPECT_TRUE(wait_for("locked 0f3a7c1e no ", 5000));
    const std::vector<std::string> calls = cleartext_calls();
    EXPECT_NE(std::find(calls.begin(), calls.end(), "Filesystem.Unmount force"), calls.end());
}

// A new session while an IDE's ContainerOpened is still being checked (here: GTask's pool, where
// the check runs, held full): the login check leaves that container to the IDE (R2-9).
TEST_F(ServiceLocksTest, TheLoginCheckLeavesAContainerWhoseOpeningIsBeingChecked) {
    setup_.times.schedule_speed = 10;    // no idle lock meanwhile
    setup_.times.login_grace_ms = 60000; // only the new session's check
    start_service();
    start_ide();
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
    ASSERT_TRUE(client_->container_opened(container_));
    EXPECT_TRUE(iterate_until([this] { return service_->opening() == 1; }, 5000));
    new_session("c9");
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() == 1; }, 5000));
    EXPECT_EQ(service_->lock_jobs(), 0u); // its locks start as it ends
    *release = true;
    EXPECT_TRUE(iterate_until([this] { return !service_->watched().empty(); }, 10000));
    EXPECT_TRUE(iterate_until([&ended] { return *ended == kHeld; }, 10000));
    EXPECT_FALSE(locked_by_udisks());
}

// R2-5 and R2-10's M05: one test for each behaviour that, broken, would leave a project unlocked
// with nobody told.

// An IDE that missed its deadline is ended through its pidfd when the drive stays busy once the
// programs Vermilion can see have ended (M01).
TEST_F(ServiceLocksTest, EndsAnIdeThatDidNotAnswerWhileItsDriveStaysBusy) {
    setup_.times.login_grace_ms = 60000;
    answer_ = false;
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_EQ(tools_->ide_endings(), std::vector<int>{vermilion::kEndGraceMs});
}

// Sleep's LockNow waits sleep_answer_ms, not answer_ms (M14).
TEST_F(ServiceLocksTest, AtSleepTheIdeIsWaitedForOnlyItsShortTime) {
    setup_.times.schedule_speed = 10; // no idle lock meanwhile
    setup_.times.login_grace_ms = 60000;
    setup_.times.answer_ms = 5000; // far above sleep_answer_ms (200)
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    start_ide();
    open_container();
    answer_ = false;
    const gint64 start = g_get_monotonic_time();
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 0; }, 10000));
    EXPECT_LT(g_get_monotonic_time() - start, 3000 * 1000);
    EXPECT_TRUE(locked_by_udisks());
}

// Sleep cuts short an idle LockNow already out: a LockNow for the sleep is sent with its own short
// time (M02).
TEST_F(ServiceLocksTest, SleepCutsShortAnIdleLockNowAlreadyOut) {
    setup_.times.login_grace_ms = 60000;
    setup_.times.answer_ms = 5000;
    answer_ = false;
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("lock_now idle", 10000));
    const gint64 start = g_get_monotonic_time();
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(wait_for("lock_now sleep", 3000));
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 0; }, 10000));
    EXPECT_LT(g_get_monotonic_time() - start, 3000 * 1000);
    EXPECT_TRUE(locked_by_udisks());
}

// An IDE that unregisters with a project open leaves it locked (M04).
TEST_F(ServiceLocksTest, LocksWhatAnIdeHadOpenWhenItUnregisters) {
    setup_.times.schedule_speed = 10;
    setup_.times.login_grace_ms = 60000;
    start_service();
    start_ide();
    open_container();
    client_->unregister();
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    EXPECT_EQ(service_->registrations(), 0u);
}

// A lock that failed keeps the project open and its idle schedule going: the next idle time asks
// for another lock (M05).
TEST_F(ServiceLocksTest, AFailedLockIsTriedAgainAtTheNextIdleTime) {
    setup_.times.login_grace_ms = 60000;
    for (int i = 0; i < vermilion::kLockStarts; ++i) {
        fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    }
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("locked 0f3a7c1e no Could not lock the encrypted project", 10000));
    EXPECT_FALSE(locked_by_udisks());
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_EQ(std::count(log_.begin(), log_.end(), "lock_now idle"), 2);
    // The whole countdown stands between the two LockNows, so a refusal that stays does not ask the
    // IDE again and again (S3b-3).
    const auto first = std::find(log_.begin(), log_.end(), "lock_now idle");
    const auto second = std::find(first + 1, log_.end(), "lock_now idle");
    EXPECT_NE(std::find(first, second, "countdown 30"), second);
}

} // namespace
} // namespace guard_test
