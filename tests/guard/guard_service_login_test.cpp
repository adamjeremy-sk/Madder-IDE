// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service end to end, about its login checks: an unlocked container left to a
// registered IDE for a while before it is locked, the checks and cleanings of sessions that come
// close together, and none of them lost.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

class LoginCheckTest : public ServiceTest {
protected:
    // The service with an IDE that has unlocked the container and not yet told of it, and the login
    // check of a new session ended.
    void check_with_an_ide() {
        setup_.times.schedule_speed = 10;    // no idle lock meanwhile
        setup_.times.login_grace_ms = 60000; // only the new session's check
        start_service();
        ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 1; }, 5000));
        start_ide();
        new_session("c9");
        ASSERT_TRUE(iterate_until([this] { return service_->login_checks() == 1; }, 5000));
    }
};

// The login check finds the project between its Unlock and its ContainerOpened: it is left to the
// IDE that is there, which tells of it soon after (R3-9).
TEST_F(LoginCheckTest, LeavesAProjectItsIdeHasNotToldOfYet) {
    check_with_an_ide();
    EXPECT_EQ(service_->lock_jobs(), 0u);
    open_container();
    iterate_for(300);
    EXPECT_FALSE(locked_by_udisks());
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

// No IDE tells of it in that time: it is locked.
TEST_F(LoginCheckTest, LocksWhatNoIdeTellsOfInTime) {
    setup_.times.login_recheck_ms = 300;
    check_with_an_ide();
    EXPECT_EQ(service_->lock_jobs(), 0u);
    const gint64 found = g_get_monotonic_time();
    ASSERT_TRUE(iterate_until([this] { return service_->lock_jobs() == 1; }, 10000));
    EXPECT_GE(g_get_monotonic_time() - found, 250 * 1000);
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
}

// The project was locked and unlocked again in that time and came back with the same loop and
// device names: another opening, which has the whole time from when it is found (S3a-6).
TEST_F(LoginCheckTest, AnotherOpeningWithTheNamesOfASuspectHasItsWholeTime) {
    fake_udisks::Script script;
    script.mount_point = mount_;
    script.reuse_numbers = true;
    fake_->set_script(script);
    setup_.times.login_recheck_ms = 1000;
    check_with_an_ide(); // the suspect
    iterate_for(700);
    const vermilion::GuardContainer suspect = container_;
    ASSERT_TRUE(LockTest::client_->unmount(container_.cleartext).is_ok());
    ASSERT_TRUE(LockTest::client_->lock(container_.loop).is_ok());
    container_ = unlocked_again();
    const gint64 opened = g_get_monotonic_time();
    ASSERT_EQ(container_.loop + container_.cleartext, suspect.loop + suspect.cleartext);
    ASSERT_TRUE(iterate_until([this] { return service_->lock_jobs() == 1; }, 10000));
    EXPECT_GE(g_get_monotonic_time() - opened, 950 * 1000);
}

// Another session's check in that time does not cut it short.
TEST_F(LoginCheckTest, ASecondCheckSoonAfterDoesNotCutThatTimeShort) {
    check_with_an_ide();
    new_session("c10");
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() == 2; }, 5000));
    EXPECT_EQ(service_->lock_jobs(), 0u);
}

// The computer is about to sleep in that time: it is locked at once.
TEST_F(LoginCheckTest, LocksItAtOnceWhenSleepComes) {
    check_with_an_ide();
    logind_->prepare("PrepareForSleep", true);
    ASSERT_TRUE(iterate_until([this] { return logind_->open_locks("sleep") == 0; }, 10000));
    EXPECT_TRUE(locked_by_udisks());
}

// Sessions that come while a cleaning hangs start no other, so held threads never gather; once it
// has ended, one more check cleans for them all (R3-16).
TEST_F(LoginCheckTest, OneCleaningIsOutAtATime) {
    tools_->hold_cleanings();
    start_service();
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() == 1; }, 10000));
    ASSERT_TRUE(
        iterate_until([this] { return tools_->cleanings() == 2; }, 10000)); // the lock's too
    for (int i = 0; i < 5; ++i) {
        new_session("s" + std::to_string(i));
        ASSERT_TRUE(iterate_until([&] { return service_->login_checks() == i + 2; }, 10000));
    }
    iterate_for(100);
    EXPECT_EQ(tools_->cleanings(), 2);
    tools_->release();
    EXPECT_TRUE(iterate_until([this] { return service_->login_checks() == 7; }, 10000));
    EXPECT_TRUE(iterate_until([this] { return tools_->cleanings() == 4; }, 10000));
}

// A session that comes while a check's find is out is not lost: another find follows (R3-18's N6).
TEST_F(LoginCheckTest, ASessionDuringAFindGetsAFindOfItsOwn) {
    tools_->hold_finds(1);
    start_service();
    ASSERT_TRUE(iterate_until([this] { return tools_->finds() == 1; }, 10000));
    new_session("c9");
    iterate_for(100);
    EXPECT_EQ(tools_->finds(), 1);
    tools_->release();
    EXPECT_TRUE(iterate_until([this] { return service_->login_checks() == 2; }, 10000));
    EXPECT_EQ(tools_->finds(), 2);
}

} // namespace
} // namespace guard_test
