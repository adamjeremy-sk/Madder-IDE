// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service end to end, about an IDE's opening of a project that meets something
// else: a lock of it that runs, waits or ends, another opening of it, or the IDE's own closing.

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

class OpeningCheckTest : public ServiceTest {};

// An IDE opens the project while a lock of it runs that has unmounted nothing yet (here it ends a
// stubborn program): the lock is given up, and the IDE's schedule watches the project (R4-8).
TEST_F(OpeningCheckTest, ALockThatRunsIsGivenUpToAnIdeThatOpensItsProject) {
    setup_.times.schedule_speed = 10;
    tools_->set_scans({fake_scan({fake_user(7003, "stubborn")})});
    tools_->set_slow_endings(nullptr); // its whole grace of 3 s, up to three times
    start_service();
    ASSERT_TRUE(iterate_until([this] { return tools_->endings_started() == 1; }, 10000));
    start_ide();
    open_container();
    EXPECT_EQ(service_->lock_jobs(), 0u);
    ASSERT_TRUE(iterate_until([this] { return tools_->ended().size() == 1; }, 10000));
    iterate_for(300); // the round it was in is its last
    EXPECT_EQ(tools_->endings_started(), 1);
    EXPECT_EQ(unmounts(), 0);
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
    EXPECT_TRUE(log_.empty());
}

// One that has begun to unmount the drive goes on: the IDE, whose check passed just before, is
// asked to keep its unsaved text and told of the lock (R4-8).
TEST_F(OpeningCheckTest, ALockThatUnmountsWhenAnIdeOpensItsProjectIsToldToItAfterLockNow) {
    setup_.times.schedule_speed = 10;
    setup_.times.login_recheck_ms = 100;
    const auto checked = std::make_shared<std::atomic<bool>>(false);
    const auto go = std::make_shared<std::atomic<bool>>(false);
    setup_.tools.check_container = [checked, go, check = setup_.tools.check_container](
                                       const vermilion::GuardContainer& container,
                                       const vermilion::UdisksClient& udisks, uid_t uid) {
        const vermilion::Status status = check(container, udisks, uid);
        *checked = true;
        while (!*go) {
            g_usleep(1000);
        }
        return status;
    };
    tools_->set_scans({fake_scan({fake_user(7002, "Xorg")})});
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    setup_.tools.find_users = [checked, find = setup_.tools.find_users](const auto& devices,
                                                                        bool hurried) {
        while (!*checked) { // the lock waits for the IDE's check before it unmounts
            g_usleep(1000);
        }
        return find(devices, hurried);
    };
    start_service();
    ASSERT_TRUE(iterate_until([this] { return service_->lock_jobs() == 1; }, 10000));
    start_ide();
    ASSERT_TRUE(client_->container_opened(container_));
    ASSERT_TRUE(iterate_until([this] { return cleartext_calls().size() == 2; }, 10000));
    *go = true;
    ASSERT_TRUE(wait_for("lock_now idle", 10000));
    tools_->set_scans({});
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    // "Not locked yet" may come before the opening is taken: a lock with no IDE tells every one.
    EXPECT_LT(std::find(log_.begin(), log_.end(), "lock_now idle"),
              std::find(log_.begin(), log_.end(), "locked 0f3a7c1e yes "));
    EXPECT_TRUE(service_->watched().empty());
    EXPECT_TRUE(tools_->ide_endings().empty());
}

// A lock that ends between an IDE's check and the guard's hearing of it: the IDE is not left to
// think that its project is open.
TEST_F(OpeningCheckTest, AnOpeningThatWasLockedMeanwhileIsRefused) {
    setup_.times.schedule_speed = 10;
    // The thread of the IDE's check: the guard's own lock reads the number too, on another.
    const auto told = std::make_shared<std::atomic<std::thread::id>>();
    const auto passed = std::make_shared<std::atomic<bool>>(false); // and read the number again
    const auto locked = std::make_shared<std::atomic<bool>>(false);
    setup_.tools.check_container = [told, check = setup_.tools.check_container](
                                       const vermilion::GuardContainer& container,
                                       const vermilion::UdisksClient& udisks, uid_t uid) {
        *told = std::this_thread::get_id();
        return check(container, udisks, uid);
    };
    setup_.tools.opening_number = [told, passed, locked, read = setup_.tools.opening_number](
                                      const vermilion::UdisksClient& udisks,
                                      const std::string& cleartext) {
        const std::uint64_t number = read(udisks, cleartext);
        if (*told == std::this_thread::get_id() && !passed->exchange(true)) {
            while (!*locked) {
                g_usleep(1000);
            }
        }
        return number;
    };
    setup_.tools.find_users = [passed, find = setup_.tools.find_users](const auto& devices,
                                                                       bool hurried) {
        while (!*passed) { // the lock waits for the IDE's check before it unmounts
            g_usleep(1000);
        }
        return find(devices, hurried);
    };
    tools_->hold_cleanings(); // the lock's record stays until the test ends
    start_service();
    ASSERT_TRUE(iterate_until([this] { return service_->lock_jobs() == 1; }, 10000));
    start_ide();
    ASSERT_TRUE(client_->container_opened(container_));
    ASSERT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    iterate_for(200); // the guard has heard of its lock's end
    *locked = true;
    EXPECT_TRUE(wait_for("refused 0f3a7c1e: Refused the guard's call ContainerOpened: it was "
                         "locked meanwhile",
                         5000));
    EXPECT_TRUE(service_->watched().empty());
}

// Another program locks the project between the guard's check and its reading of the opening's
// number, and opens it again, with the same names, before or after that reading: the IDE's opening
// has gone, so it is refused, and the one that stands is nobody's: a login check locks it (R5-1).
TEST_F(OpeningCheckTest, AnOpeningReplacedDuringItsCheckIsNotTakenForTheNextOne) {
    fake_udisks::Script script;
    script.mount_point = mount_;
    script.reuse_numbers = true;
    fake_->set_script(script);
    setup_.times.login_grace_ms = 60000;
    setup_.times.login_recheck_ms = 100;
    setup_.times.schedule_speed = 1;
    for (const bool before : {false, true}) {
        const auto replaced = std::make_shared<std::atomic<bool>>(false);
        const auto checked = std::make_shared<std::atomic<bool>>(false);
        FakeLockTools& fakes = *tools_;
        setup_.tools = fakes.tools();
        setup_.tools.check_container = [checked, check = setup_.tools.check_container](
                                           const vermilion::GuardContainer& container,
                                           const vermilion::UdisksClient& udisks, uid_t uid) {
            const vermilion::Status status = check(container, udisks, uid);
            *checked = true;
            return status;
        };
        setup_.tools.opening_number =
            [this, before, replaced, checked, read = setup_.tools.opening_number](
                const vermilion::UdisksClient& udisks, const std::string& cleartext) {
                if (!*checked || replaced->exchange(true)) {
                    return read(udisks, cleartext);
                }
                LockTest::client_->unmount(container_.cleartext);
                LockTest::client_->lock(container_.loop);
                const std::uint64_t none = read(udisks, cleartext);
                EXPECT_EQ(unlocked_again().cleartext, container_.cleartext);
                return before ? read(udisks, cleartext) : none;
            };
        start_service();
        start_ide();
        ASSERT_TRUE(client_->container_opened(container_));
        EXPECT_TRUE(wait_for("refused 0f3a7c1e: Refused the guard's call ContainerOpened: it was "
                             "locked meanwhile",
                             5000));
        EXPECT_TRUE(service_->watched().empty());
        EXPECT_TRUE(iterate_until([this] { return !fake_->has(container_.cleartext); }, 10000));
        // The lock detaches the loop last: not of the next opening.
        EXPECT_TRUE(iterate_until([this] { return service_->lock_jobs() == 0; }, 10000));
        client_.reset();
        service_.reset();
        log_.clear();
        container_ = unlocked_again();
    }
}

// One that closes a project while its opening is still being checked: it is not taken as open.
TEST_F(OpeningCheckTest, AProjectClosedWhileItsOpeningIsCheckedIsNotTaken) {
    setup_.times.schedule_speed = 10;
    setup_.times.login_grace_ms = 60000;
    setup_.times.login_recheck_ms = 100;
    start_service();
    start_ide();
    hold_udisks();
    ASSERT_TRUE(client_->container_opened(container_));
    ASSERT_TRUE(iterate_until([this] { return service_->opening() == 1; }, 5000));
    client_->container_closed(container_.digits);
    iterate_for(100); // the guard has heard of it
    release_udisks();
    ASSERT_TRUE(iterate_until([this] { return service_->opening() == 0; }, 5000));
    EXPECT_TRUE(service_->watched().empty());
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    EXPECT_FALSE(logged("refused"));
}

// It opens the project between two starts of a lock that udisks refuses: nothing was undone, so the
// lock is given up and the IDE asked nothing (R5-8).
TEST_F(OpeningCheckTest, ARefusedLockIsGivenUpBetweenItsStarts) {
    setup_.times.schedule_speed = 10;
    setup_.times.lock.watch_ms = 1500; // between the starts
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    start_service();
    ASSERT_TRUE(iterate_until([this] { return unmounts() == 1; }, 10000));
    iterate_for(200); // the refusal has been looked into
    start_ide();
    open_container();
    EXPECT_EQ(service_->lock_jobs(), 0u);
    iterate_for(1600); // past its next start
    EXPECT_EQ(unmounts(), 1);
    EXPECT_TRUE(log_.empty()) << log_.front();
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

} // namespace
} // namespace guard_test
