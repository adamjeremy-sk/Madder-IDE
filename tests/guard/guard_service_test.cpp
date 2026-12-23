// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service end to end: the idle countdown and its lock told to the IDE, input
// that cancels it, the callers and containers it refuses, the room for registrations, the login
// check, and a lock held up by the session's core.

#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>

#include "guard_test_values.h"
#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

using vermilion::GuardCall;
using vermilion::GuardMethod;

TEST(GuardTimesTest, TheDefaultsAreTheRealTimes) {
    const vermilion::GuardTimes times;
    EXPECT_EQ(times.answer_ms, 5000);
    EXPECT_EQ(times.sleep_answer_ms, 1500);
    EXPECT_EQ(times.sleep_unknown_ms, 4500);
    EXPECT_EQ(vermilion::DriveFinderTimes{}.sleep_scan_ms, 2500);
    EXPECT_EQ(times.login_grace_ms, 10000);
    EXPECT_EQ(times.login_recheck_ms, 10000);
    EXPECT_EQ(times.input_store_ms, 10000);
    EXPECT_EQ(times.schedule_speed, 1);
    EXPECT_EQ(times.countdown_look_ms, 1000);
    EXPECT_EQ(times.setting_wait_ms, 2000);
    EXPECT_EQ(times.lock.lock_retry_ms, vermilion::SecureLockTimes{}.lock_retry_ms);
}

TEST(RegistrationRoomTest, TakesEightIdesAndOneOfEachProcess) {
    EXPECT_TRUE(vermilion::check_registration_room({}, 10));
    EXPECT_TRUE(vermilion::check_registration_room({1, 2, 3, 4, 5, 6, 7}, 10));
    EXPECT_EQ(vermilion::check_registration_room({1, 2, 3, 4, 5, 6, 7, 8}, 10).error().message,
              "Refused the guard's call Register: 8 IDEs are registered, the most there may be");
    EXPECT_EQ(vermilion::check_registration_room({3, 10}, 10).error().message,
              "Refused the guard's call Register: this program is registered already");
}

TEST_F(ServiceTest, CountsDownThenLocksAndTellsTheIde) {
    tools_->set_scans({fake_scan({fake_user(7001, "make"), fake_user(7002, "Xorg")})});
    start_service();
    start_ide();
    open_container();
    // The countdown names the programs the lock will end: not the session's core.
    ASSERT_TRUE(wait_for("countdown "));
    const std::string countdown = log_.front();
    EXPECT_EQ(countdown.substr(countdown.rfind(' ')), " make") << countdown;
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes"));
    EXPECT_TRUE(logged("lock_now idle"));
    EXPECT_TRUE(locked_by_udisks());
    EXPECT_TRUE(service_->watched().empty());
    ASSERT_FALSE(tools_->ended().empty());
    EXPECT_EQ(tools_->ended().front(), std::vector<pid_t>{7001});
    EXPECT_EQ(tools_->ide_endings(), std::vector<int>{}); // it answered: never ended
}

TEST_F(ServiceTest, InputBeforeTheLockCancelsTheCountdown) {
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("countdown "));
    client_->activity();
    ASSERT_TRUE(wait_for("cancelled", 5000));
    iterate_for(400); // past the lock time the countdown had
    EXPECT_FALSE(logged("lock_now"));
    EXPECT_FALSE(locked_by_udisks());
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

TEST_F(ServiceTest, RefusesACallerThatIsNotTheProgramItNames) {
    start_service();
    // Register naming another process.
    GuardCall call = sample_call(GuardMethod::Register);
    const RegisterFds fds;
    const RegisterFds other;
    {
        const vermilion::GuardVariant arguments = guard_call_arguments(call);
        g_autoptr(GUnixFDList) list = fds.list();
        EXPECT_EQ(raw_call("Register", arguments.get(), list),
                  "Refused the guard's call Register: it does not come from the program it names");
    }
    // Register with an executable that is not a regular file.
    call.ide.pid = static_cast<std::uint32_t>(::getpid());
    const vermilion::GuardVariant arguments = guard_call_arguments(call);
    {
        g_autoptr(GUnixFDList) list = fd_list({fds.read_end.get(), other.read_end.get()});
        EXPECT_EQ(raw_call("Register", arguments.get(), list),
                  "Refused the guard's call Register: its executable is not a regular file");
    }
    // A second registration of one process, and a call on another program's registration.
    start_ide();
    {
        g_autoptr(GUnixFDList) list = fds.list();
        EXPECT_EQ(raw_call("Register", arguments.get(), list),
                  "Refused the guard's call Register: this program is registered already");
    }
    EXPECT_EQ(raw_call("Activity", g_variant_new("(s)", client_->id().c_str()), nullptr),
              "Refused the guard's call Activity: it is not a registration of the program that "
              "called");
    EXPECT_EQ(service_->registrations(), 1u);
}

TEST_F(ServiceTest, ClosesTheIdesExecutableOnceItHasReadIt) {
    g_autofree char* exe = g_file_read_link("/proc/self/exe", nullptr);
    ASSERT_NE(exe, nullptr);
    const auto holds_exe = [&exe] {
        GDir* fds = g_dir_open("/proc/self/fd", 0, nullptr);
        bool held = false;
        while (const char* name = fds != nullptr ? g_dir_read_name(fds) : nullptr) {
            g_autofree char* target =
                g_file_read_link((std::string("/proc/self/fd/") + name).c_str(), nullptr);
            held = held || (target != nullptr && std::string(target) == exe);
        }
        if (fds != nullptr) {
            g_dir_close(fds);
        }
        return held;
    };
    start_service();
    start_ide();
    EXPECT_TRUE(iterate_until([&holds_exe] { return !holds_exe(); }, 5000));
}

TEST_F(ServiceTest, RefusesAContainerThatUdisksDoesNotShowAsGiven) {
    start_service();
    start_ide();
    vermilion::GuardContainer wrong = container_;
    wrong.inode += 1;
    ASSERT_TRUE(client_->container_opened(wrong));
    ASSERT_TRUE(wait_for("refused 0f3a7c1e: Refused the guard's call ContainerOpened: its loop "
                         "does not hold its file",
                         5000));
    EXPECT_TRUE(service_->watched().empty());
}

TEST_F(ServiceTest, LocksAnUnlockedContainerThatNoIdeClaimsAfterTheGrace) {
    start_service();
    ASSERT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    EXPECT_TRUE(iterate_until([this] { return service_->login_checks() == 1; }, 5000));
}

TEST_F(ServiceTest, KeepsAContainerThatAnIdeRegisteredAgainWithinTheGrace) {
    setup_.times.login_grace_ms = 1000;
    setup_.times.schedule_speed = 10; // no idle lock meanwhile
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() == 1; }, 10000));
    EXPECT_FALSE(locked_by_udisks());
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

TEST_F(ServiceTest, UnmountsByForceAndWaitsWhileTheSessionsCoreHoldsTheDrive) {
    tools_->set_scans({fake_scan({fake_user(7002, "Xorg")})});
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    start_service();
    start_ide();
    open_container();
    ASSERT_TRUE(wait_for("locked 0f3a7c1e no "));
    EXPECT_FALSE(locked_by_udisks());
    const std::vector<std::string> calls = cleartext_calls();
    EXPECT_NE(std::find(calls.begin(), calls.end(), "Filesystem.Unmount force"), calls.end());
    EXPECT_TRUE(tools_->ended().empty()); // the core is never ended
    tools_->set_scans({});
    ASSERT_TRUE(wait_for("locked 0f3a7c1e yes", 10000));
    EXPECT_TRUE(locked_by_udisks());
}

} // namespace
} // namespace guard_test
