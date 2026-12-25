// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of what the IDE's client of the guard sends and passes on: activity at most once in ten
// seconds, the IDE's calls, the guard's signals for its id, refused containers, what it does while
// the guard is gone, and the IDE's facts from its environment.

#include <gio/gio.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <map>
#include <string>
#include <vector>

#include "core/version.h"
#include "guard_client_fixture.h"
#include "project/guard_settings.h"

namespace madder {
namespace {

using fake_guard::iterate_for;
using fake_guard::iterate_until;
using guard_test::sample_container;

TEST_F(GuardClientTest, TellsOfActivityAtMostOnceInTenSeconds) {
    start();
    client_->activity();
    client_->activity();
    now_us_ += std::int64_t{kGuardActivityIntervalMs} * 1000 - 1;
    client_->activity();
    barrier();
    EXPECT_EQ(calls("Activity"), (std::vector<std::string>{"('ide-1',)"}));
    now_us_ += 1;
    client_->activity();
    client_->activity();
    barrier();
    EXPECT_EQ(calls("Activity").size(), 2u);
}

TEST_F(GuardClientTest, SendsWhatTheIdeTellsIt) {
    start();
    ASSERT_TRUE(client_->container_opened(sample_container()));
    client_->set_work(true);
    client_->answer(7);
    client_->container_closed("0f3a7c1e");
    client_->set_work(false);
    client_->unregister();
    EXPECT_FALSE(client_->registered());
    client_->activity(); // not registered: dropped
    barrier();
    const std::vector<std::string> opened = calls("ContainerOpened");
    ASSERT_EQ(opened.size(), 1u);
    EXPECT_EQ(opened[0].rfind("('ide-1', {'file': <[byte 0x2f, 0x68, 0x6f, 0x6d, 0x65", 0), 0u)
        << opened[0];
    EXPECT_NE(opened[0].find("'digits': <'0f3a7c1e'>"), std::string::npos);
    EXPECT_EQ(calls("SetWork"), (std::vector<std::string>{"('ide-1', true)", "('ide-1', false)"}));
    EXPECT_EQ(calls("Answer"), (std::vector<std::string>{"('ide-1', 7)"}));
    EXPECT_EQ(calls("ContainerClosed"), (std::vector<std::string>{"('ide-1', '0f3a7c1e')"}));
    EXPECT_EQ(calls("Unregister"), (std::vector<std::string>{"('ide-1',)"}));
    EXPECT_TRUE(calls("Activity").empty());
    // The ping registered it again, with nothing open.
    ASSERT_TRUE(iterate_until([this] { return client_->registered(); }));
    EXPECT_EQ(client_->id(), "ide-2");
    EXPECT_EQ(calls("ContainerOpened").size(), 1u);
}

TEST_F(GuardClientTest, PassesSignalsForItsIdToTheIdeAndNoOthers) {
    start();
    GuardSignal signal;
    signal.id = "ide-9";
    for (const GuardSignalKind kind :
         {GuardSignalKind::Countdown, GuardSignalKind::LockNow, GuardSignalKind::Cover}) {
        signal.kind = kind;
        guard_.emit(signal); // another IDE's
    }
    guard_.emit_raw("Countdown", g_variant_new("(s)", "ide-1"));
    guard_.emit_raw("Locked", g_variant_new("(ssbs)", "ide-1", "../x", TRUE, ""));
    signal.id = "ide-1";
    signal.kind = GuardSignalKind::Countdown;
    signal.seconds = 30;
    signal.programs = {"make", std::string("bad\xff\0name", 9)};
    guard_.emit(signal);
    signal.kind = GuardSignalKind::CountdownCancelled;
    guard_.emit(signal);
    signal.kind = GuardSignalKind::LockNow;
    signal.reason = GuardLockReason::Sleep;
    signal.serial = 12;
    guard_.emit(signal);
    signal.kind = GuardSignalKind::Locked;
    signal.digits = "0f3a7c1e";
    signal.locked = false;
    signal.message = "not locked yet";
    guard_.emit(signal);
    signal.kind = GuardSignalKind::Cover;
    guard_.emit(signal);
    ASSERT_TRUE(iterate_until([this] { return logged("cover"); }));
    const std::vector<std::string> expected = {
        "crash_pipe", "registered ide-1",  "countdown 30 make bad\xef\xbf\xbd\xef\xbf\xbdname",
        "cancelled",  "lock_now sleep 12", "locked 0f3a7c1e no not locked yet",
        "cover"};
    EXPECT_EQ(log_, expected);
}

TEST_F(GuardClientTest, ReportsAContainerTheGuardRefusedAndForgetsIt) {
    start();
    guard_.refuse_next("ContainerOpened", "its loop does not hold its file");
    ASSERT_TRUE(client_->container_opened(sample_container()));
    ASSERT_TRUE(iterate_until([this] { return log_.size() == 3; }));
    EXPECT_EQ(log_[2], "refused 0f3a7c1e: its loop does not hold its file");
    guard_.leave();
    guard_.come_back();
    ASSERT_TRUE(iterate_until([this] { return logged("registered ide-2"); }));
    barrier();
    EXPECT_EQ(calls("ContainerOpened").size(), 1u);
}

TEST_F(GuardClientTest, RefusesAContainerWithoutAGuardOrThatBreaksTheRules) {
    guard_.leave();
    make_client();
    iterate_for(100);
    EXPECT_FALSE(client_->registered());
    EXPECT_EQ(client_->container_opened(sample_container()).error().message,
              kGuardNotRunningReason);
    GuardContainer bad = sample_container();
    bad.digits = "0F3A7C1E";
    EXPECT_EQ(client_->container_opened(bad).error().message,
              "Refused the guard's call ContainerOpened: its digits are not a container's digits");
}

TEST(GuardGoneTest, LocksOnlyWhenSomethingIsOpenAndTheGuardHasBeenGoneTenSeconds) {
    const struct {
        std::int64_t ms;
        bool open;
        GuardGoneAction action;
    } rows[] = {{0, true, GuardGoneAction::Wait},
                {kGuardGoneMs - 1, true, GuardGoneAction::Wait},
                {kGuardGoneMs, true, GuardGoneAction::LockAll},
                {kGuardGoneMs * 100, true, GuardGoneAction::LockAll},
                {kGuardGoneMs, false, GuardGoneAction::Wait},
                {-1, true, GuardGoneAction::Wait}};
    for (const auto& row : rows) {
        EXPECT_EQ(guard_gone_action(row.ms, row.open), row.action) << row.ms << " " << row.open;
    }
}

TEST(GuardIdeTest, TakesItsFactsFromTheEnvironment) {
    // A table, not the process's environment: GLib's threads may read it meanwhile.
    const std::map<std::string, std::string> environment = {
        {"DISPLAY", ":1"}, {"XDG_SESSION_TYPE", "x11"}, {"XDG_CURRENT_DESKTOP", "XFCE"}};
    const GuardIde ide = guard_ide_from_environment([&](const char* name) -> const char* {
        const auto found = environment.find(name);
        return found != environment.end() ? found->second.c_str() : nullptr;
    });
    EXPECT_EQ(ide.pid, static_cast<std::uint32_t>(::getpid()));
    EXPECT_EQ(ide.version, vermilion::program_version());
    EXPECT_EQ(ide.display, ":1");
    EXPECT_EQ(ide.wayland_display, "");
    EXPECT_EQ(ide.session_type, "x11");
    EXPECT_EQ(ide.desktop, "XFCE");
    EXPECT_EQ(ide.config_dir, g_get_user_config_dir());
    EXPECT_EQ(ide.state_dir, g_get_user_state_dir());
    EXPECT_TRUE(ide.maps.empty());
    EXPECT_TRUE(check_guard_ide(ide));
}

} // namespace
} // namespace madder
