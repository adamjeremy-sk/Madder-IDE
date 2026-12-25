// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service with logind: sleep and its delay lock, a session that ends, a
// session's leader that ends or a session already closing (the logout), and the last input of a
// session kept in the runtime folder across a restart of the guard.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>

#include "apps/madder-guard/input_store.h"
#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

// A child of the test that lives until the test closes its pipe, then ends by itself.
class Sleeper {
public:
    Sleeper() {
        int ends[2] = {-1, -1};
        EXPECT_EQ(::pipe2(ends, O_CLOEXEC), 0);
        pid_ = ::fork();
        if (pid_ == 0) {
            ::close(ends[1]);
            ::prctl(PR_SET_PDEATHSIG, SIGKILL);
            char byte = 0;
            while (::read(ends[0], &byte, 1) > 0) {
            }
            ::_exit(0);
        }
        ::close(ends[0]);
        pipe_ = ends[1];
    }
    ~Sleeper() { end(); }
    pid_t pid() const { return pid_; }
    void end() {
        if (pipe_ >= 0) {
            ::close(pipe_);
            pipe_ = -1;
            ::waitpid(pid_, nullptr, 0);
        }
    }

private:
    pid_t pid_ = -1;
    int pipe_ = -1;
};

// The IDE's session "2", given by logind for this process.
void serve_session(fake_logind::FakeLogind& logind, const std::string& id, guint32 leader) {
    logind.add_session({id, static_cast<guint32>(::getuid()), "user", "x11", leader, false}, false);
    logind.set_session_of(static_cast<guint32>(::getpid()), id);
}

TEST_F(ServiceTest, LocksEveryContainerBeforeSleepAndHoldsTheDelayLockUntilThen) {
    setup_.times.schedule_speed = 10; // no idle lock meanwhile
    start_service();
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
    start_ide();
    open_container();
    answer_ = false; // the lock comes after the deadline all the same
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(wait_for("lock_now sleep", 5000));
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 0; }, 5000));
    EXPECT_TRUE(locked_by_udisks());
    EXPECT_TRUE(tools_->ide_endings().empty()); // the drive was not busy: the IDE is left alone
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 5000));
    logind_->prepare("PrepareForSleep", false);
    EXPECT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
}

// A closed system bus would leave the guard deaf to sleep, shutdown and logout: its owner is told.
TEST_F(ServiceTest, TellsItsOwnerWhenTheSystemBusCloses) {
    int closed = 0;
    setup_.system_bus_closed = [&closed] { ++closed; };
    start_service();
    iterate_for(200);
    EXPECT_EQ(closed, 0);
    g_dbus_connection_close_sync(system_bus_, nullptr, nullptr);
    EXPECT_TRUE(iterate_until([&closed] { return closed == 1; }, 3000));
}

TEST_F(ServiceTest, LocksTheProjectsOfASessionThatEnds) {
    setup_.times.schedule_speed = 10;
    serve_session(*logind_, "2", 0);
    start_service();
    start_ide();
    open_container();
    iterate_for(100); // logind has named the IDE's session
    logind_->remove_session("2");
    ASSERT_TRUE(wait_for("lock_now logout", 5000));
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 5000));
    EXPECT_TRUE(locked_by_udisks());
}

TEST_F(ServiceTest, TheEndOfTheSessionsLeaderIsTheLogout) {
    setup_.times.schedule_speed = 10;
    Sleeper leader;
    serve_session(*logind_, "3", static_cast<guint32>(leader.pid()));
    start_service();
    start_ide();
    open_container();
    iterate_for(100);
    EXPECT_FALSE(logged("lock_now"));
    leader.end(); // logind keeps the session "closing" and tells of nothing
    ASSERT_TRUE(wait_for("lock_now logout", 5000));
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 5000));
}

TEST_F(ServiceTest, LocksWhatTheIdeOfAClosingSessionOpens) {
    setup_.times.schedule_speed = 10;
    serve_session(*logind_, "4", 0);
    logind_->set_state("4", "closing");
    start_service();
    start_ide();
    iterate_for(100);
    open_container();
    ASSERT_TRUE(wait_for("lock_now logout", 5000));
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 5000));
}

TEST_F(ServiceTest, LocksTheScreenWhileWorkRunsCoversWhenItDoesNotAndLocksOnceWorkEnds) {
    serve_session(*logind_, "2", 0);
    start_service();
    start_ide();
    client_->set_work(true);
    open_container();
    ASSERT_TRUE(wait_for("cover"));
    EXPECT_TRUE(logged("cancelled"));
    EXPECT_EQ(logind_->locked(), std::vector<std::string>{"2"});
    EXPECT_FALSE(logged("lock_now"));
    client_->set_work(false);
    ASSERT_TRUE(wait_for("lock_now idle", 5000));
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 5000));
}

// The input store says the session's last input was 10 s ago: 2,000 s on the schedule's clock, past
// the 5 lock minutes.
class KeptInputTest : public ServiceTest {
protected:
    void open_with_an_old_kept_input() {
        serve_session(*logind_, "2", 0);
        ASSERT_TRUE(madder::write_input_store(at("run"),
                                              {{"2", g_get_monotonic_time() - 10 * 1000 * 1000}}));
        start_service();
        madder::GuardIde ide;
        ide.session_type = "x11";
        ide.display = ":5"; // the fixture's maker gives a FakeIdleSource for it
        start_ide(ide);
        open_container();
    }
};

// The guard restarted while the person was away: the IDE was there before it. The idle source that
// starts again is not input (R1d-5): the whole countdown comes at once, then the lock.
TEST_F(KeptInputTest, AnIdeOlderThanTheGuardCountsFromTheSessionsKeptInput) {
    setup_.start_time = G_MAXUINT64;     // this process, the IDE, is older
    setup_.newest_opening = G_MAXUINT64; // and so is the opening it tells of again
    setup_.times.schedule_speed = 20;    // from its registration it would lock after 15 s
    open_with_an_old_kept_input();
    ASSERT_TRUE(wait_for("countdown 30", 5000));
    EXPECT_FALSE(logged("lock_now"));
    ASSERT_TRUE(wait_for("lock_now idle", 8000));
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 5000));
}

// An IDE started since: its person is there, so it counts from its registration, whatever input
// the session had before (S3c-1).
TEST_F(KeptInputTest, AnIdeStartedSinceTheGuardCountsFromItsRegistration) {
    setup_.start_time = 1;               // the IDE is younger
    setup_.newest_opening = G_MAXUINT64; // its opening of the project does not count here
    setup_.times.schedule_speed = 40;
    open_with_an_old_kept_input();
    iterate_for(2000); // of the 7.5 s its lock minutes take
    EXPECT_FALSE(logged("countdown"));
    EXPECT_FALSE(logged("lock_now"));
}

// logind that does not name the IDE's session at first is asked again, so that the logout is known.
TEST_F(ServiceTest, AsksLogindAgainForTheSessionOfAnIde) {
    setup_.times.schedule_speed = 10;
    setup_.times.login_grace_ms = 60000;
    setup_.times.session_ask_ms = 300;
    start_service();
    start_ide();
    open_container();
    serve_session(*logind_, "2", 0); // from now on it knows it
    iterate_for(500);
    logind_->remove_session("2");
    EXPECT_TRUE(wait_for("lock_now logout", 5000));
}

// A project whose lock fails after its session ended is not left to the next idle time: nobody is
// there, so it is tried again until it is locked.
TEST_F(ServiceTest, ALockThatFailsAfterTheLogoutIsTriedAgain) {
    serve_session(*logind_, "2", 0);
    setup_.times.schedule_speed = 10; // no idle lock meanwhile
    setup_.times.login_grace_ms = 60000;
    setup_.times.lock.unseen_retry_ms = 200;
    for (int i = 0; i < madder::kLockStarts; ++i) {
        fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    }
    start_service();
    start_ide();
    open_container();
    iterate_for(100); // logind has named the IDE's session
    logind_->remove_session("2");
    ASSERT_TRUE(wait_for("lock_now logout", 5000));
    EXPECT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
}

// The same IDE that opens another project after the guard's restart: its person is there (R4-10).
TEST_F(KeptInputTest, AnOpeningNewerThanTheGuardIsInput) {
    setup_.start_time = G_MAXUINT64;
    setup_.times.schedule_speed = 40;
    open_with_an_old_kept_input();
    iterate_for(2000); // of the 7.5 s its lock minutes take
    EXPECT_FALSE(logged("countdown"));
    EXPECT_FALSE(logged("lock_now"));
}

// So it is in an IDE that had no input for longer than the lock minutes, whatever number the kernel
// gives, or none (R4-10).
TEST_F(ServiceTest, OpeningAProjectIsInput) {
    setup_.times.schedule_speed = 100; // 5 lock minutes in 3 s
    setup_.times.login_grace_ms = 60000;
    for (const bool numbered : {true, false}) {
        if (!numbered) {
            setup_.newest_opening = 0;
            setup_.tools.opening_number = [](const auto&, const auto&) { return 0; };
        }
        start_service();
        start_ide();
        iterate_for(3500);
        open_container();
        iterate_for(1500);
        EXPECT_TRUE(log_.empty()) << log_.front() << (numbered ? "" : ", not numbered");
        client_.reset();
        service_.reset();
        log_.clear();
    }
}

TEST_F(ServiceTest, KeepsAnInputThatCameBeforeLogindNamedTheSession) {
    setup_.times.schedule_speed = 10;
    serve_session(*logind_, "2", 0);
    logind_->hold_session_answers();
    start_service();
    start_ide();
    open_container();
    const std::int64_t before = g_get_monotonic_time();
    client_->activity();
    iterate_for(300); // the Activity reaches the guard; logind has not named the session yet
    logind_->answer_held();
    ASSERT_TRUE(iterate_until(
        [this, before] {
            const madder::LastInputs stored = madder::read_input_store(at("run"));
            return stored.count("2") != 0 && stored.at("2") >= before;
        },
        5000));
}

TEST_F(ServiceTest, KeepsTheLastInputOfEachSessionInTheRuntimeFolder) {
    setup_.times.schedule_speed = 10;
    serve_session(*logind_, "2", 0);
    start_service();
    start_ide();
    open_container();
    const std::int64_t before = g_get_monotonic_time();
    client_->activity();
    ASSERT_TRUE(iterate_until(
        [this, before] {
            const madder::LastInputs stored = madder::read_input_store(at("run"));
            return stored.count("2") != 0 && stored.at("2") >= before;
        },
        5000));
    EXPECT_EQ(mode_of("run/madder-guard"), 0700u);
    EXPECT_EQ(mode_of("run/madder-guard/last-input"), 0600u);
}

} // namespace
} // namespace guard_test
