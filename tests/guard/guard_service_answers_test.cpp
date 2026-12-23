// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service end to end, about what an IDE has said to it: an answer that came
// late, or a registration again, is known to every lock of its projects, so no IDE that is there
// and answers is ended.

#include <gtest/gtest.h>
#include <unistd.h>

#include <string>

#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

const std::string kBusy = "org.freedesktop.UDisks2.Error.DeviceBusy";
const std::string kNotAuthorized = "org.freedesktop.UDisks2.Error.NotAuthorized";

class AnswersTest : public ServiceTest {
protected:
    void SetUp() override {
        ServiceTest::SetUp();
        setup_.times.login_grace_ms = 60000; // no login check
    }
};

// The IDE answers late and closes the project; its lock fails and is started again with nobody to
// tell, and then the drive is busy. The answer holds for that start too (R4-3 (a)).
TEST_F(AnswersTest, ALateAnswerHoldsForALockStartedAgain) {
    setup_.times.lock.watch_ms = 300; // between the starts: room for the answer
    setup_.times.lock.unseen_retry_ms = 300;
    for (int i = 0; i < vermilion::kLockStarts; ++i) {
        fake_->fail_next("Filesystem.Unmount", kNotAuthorized, "no");
    }
    fake_->fail_next("Filesystem.Unmount", kBusy, "busy");
    start_service();
    start_ide();
    open_container();
    answer_ = false;
    ASSERT_TRUE(iterate_until([this] { return unmounts() == 1; }, 10000));
    client_->answer(last_serial_);
    client_->container_closed(container_.digits);
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    EXPECT_GT(unmounts(), vermilion::kLockStarts);
    EXPECT_TRUE(tools_->ide_endings().empty());
    EXPECT_EQ(service_->registrations(), 1u);
}

// An IDE gives its registration back with the project open and registers again, the same process,
// while the lock of the project runs: it is spared (R4-3 (b)).
TEST_F(AnswersTest, AnIdeThatCameBackIsNotEndedByItsOldLock) {
    setup_.times.ide_left_ms = 300;
    tools_->set_scans({fake_scan({fake_user(7002, "Xorg")})}); // the lock waits meanwhile
    fake_->fail_next("Filesystem.Unmount", kBusy, "busy");
    for (int i = 0; i < 4; ++i) {
        fake_->fail_next("Encrypted.Lock", kBusy, "busy");
    }
    setup_.times.lock.unseen_retry_ms = 100;
    start_service();
    start_ide();
    open_container();
    client_->unregister();
    ASSERT_TRUE(iterate_until([this] { return unmounts() == 1; }, 10000));
    start_ide();
    iterate_for(400); // past the time an IDE that left has
    tools_->set_scans({});
    EXPECT_TRUE(iterate_until([this] { return !fake_->has(container_.cleartext); }, 10000));
    EXPECT_TRUE(tools_->ide_endings().empty());
    EXPECT_EQ(service_->registrations(), 1u);
}

// One that left and did not come back is ended, when it still holds the drive after a while.
TEST_F(AnswersTest, AnIdeThatLeftForGoodIsEnded) {
    setup_.times.ide_left_ms = 300;
    fake_->fail_next("Filesystem.Unmount", kBusy, "busy");
    for (int i = 0; i < 2; ++i) {
        fake_->fail_next("Encrypted.Lock", kBusy, "busy");
    }
    start_service();
    start_ide();
    open_container();
    client_->unregister();
    EXPECT_TRUE(iterate_until([this] { return !tools_->ide_endings().empty(); }, 10000));
    EXPECT_TRUE(iterate_until([this] { return !fake_->has(container_.cleartext); }, 10000));
}

} // namespace
} // namespace guard_test
