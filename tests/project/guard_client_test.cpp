// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the IDE's client of the guard against the fake guard: the registration and its
// descriptors, the guard leaving and coming back, the client going with calls unanswered, and ping.

#include <fcntl.h>
#include <gio/gio.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <algorithm>
#include <string>
#include <vector>

#include "guard_client_fixture.h"
#include "project/elf_build_id.h"
#include "project/process_maps.h"

namespace vermilion {
namespace {

using fake_guard::iterate_for;
using fake_guard::iterate_until;
using guard_test::open_descriptors;
using guard_test::sample_container;
using guard_test::sample_ide;

TEST_F(GuardClientTest, RegistersWithItsFactsAndHandsTheCrashPipeOver) {
    g_autofree char* exe = g_file_read_link("/proc/self/exe", nullptr);
    ASSERT_NE(exe, nullptr);
    start();
    EXPECT_EQ(client_->id(), "ide-1");
    EXPECT_EQ(log_, (std::vector<std::string>{"crash_pipe", "registered ide-1"}));
    const std::vector<fake_guard::Registration> registrations = guard_.registrations();
    ASSERT_EQ(registrations.size(), 1u);
    const GuardIde& ide = registrations[0].ide;
    EXPECT_EQ(ide.pid, static_cast<std::uint32_t>(::getpid()));
    EXPECT_EQ(ide.version, "0.4.0");
    EXPECT_EQ(ide.display, ":0");
    EXPECT_EQ(ide.wayland_display, "wayland-0");
    EXPECT_EQ(ide.session_type, "wayland");
    EXPECT_EQ(ide.desktop, "ubuntu:GNOME");
    EXPECT_FALSE(ide.kde_idle_notice);
    // Its folders as GLib resolves them in the IDE, filled in over the ones it was given.
    EXPECT_EQ(ide.config_dir, g_get_user_config_dir());
    EXPECT_EQ(ide.data_dir, g_get_user_data_dir());
    EXPECT_EQ(ide.cache_dir, g_get_user_cache_dir());
    EXPECT_EQ(ide.state_dir, g_get_user_state_dir());
    // Its own maps, which place a function of this program in its file.
    const Result<std::vector<MapsEntry>> maps = parse_process_maps(ide.maps);
    ASSERT_TRUE(maps) << maps.error().message;
    const auto here = reinterpret_cast<std::uint64_t>(&open_descriptors);
    const std::optional<MapsLocation> place = locate(maps.value(), here);
    ASSERT_TRUE(place.has_value());
    EXPECT_EQ(place->path, exe);
    // The executable's build ID, read through the descriptor the guard got.
    const GuardFd own(::open("/proc/self/exe", O_RDONLY | O_CLOEXEC));
    EXPECT_EQ(registrations[0].build_id, elf_build_id(own.get()).value());
    // What the IDE writes on its end arrives at the guard; the guard holds the only read end.
    ASSERT_EQ(pipes_.size(), 1u);
    ASSERT_EQ(::write(pipes_[0], "crash!", 6), 6);
    EXPECT_EQ(guard_.read_pipe("ide-1", 6), "crash!");
    EXPECT_EQ(descriptors_to(link_of(pipes_[0])), 2); // the IDE's write end, the guard's read end
    guard_.leave();
    EXPECT_EQ(descriptors_to(link_of(pipes_[0])), 1);
}

TEST_F(GuardClientTest, TellsTheGuardOfTheKdeIdleNoticeItIsGiven) {
    ide_.kde_idle_notice = true;
    start();
    const std::vector<fake_guard::Registration> registrations = guard_.registrations();
    ASSERT_EQ(registrations.size(), 1u);
    EXPECT_TRUE(registrations[0].ide.kde_idle_notice);
}

TEST_F(GuardClientTest, KeepsNoDescriptorOfItsExecutable) {
    g_autofree char* exe = g_file_read_link("/proc/self/exe", nullptr);
    const int before = descriptors_to(exe);
    start();
    barrier();
    EXPECT_EQ(guard_.registrations().size(), 1u);
    // Closed by the IDE once sent, and by the guard once read.
    EXPECT_EQ(descriptors_to(exe), before);
}

TEST_F(GuardClientTest, LeavesNoDescriptorOpenOnAnyPath) {
    iterate_for(20);
    const int before = open_descriptors();
    start();
    guard_.leave();
    ASSERT_TRUE(iterate_until([this] { return logged("lost"); }));
    guard_.refuse_next("Register", "not now");
    guard_.come_back();
    ASSERT_TRUE(iterate_until([this] { return calls("Register").size() == 2; }));
    iterate_for(50);
    EXPECT_FALSE(client_->registered());
    barrier(); // registers again
    ASSERT_TRUE(iterate_until([this] { return client_->registered(); }));
    {
        // Registers that the guard refuses for their descriptors.
        int ends[2];
        ASSERT_EQ(::pipe2(ends, O_CLOEXEC), 0);
        const GuardFd read_end(ends[0]), write_end(ends[1]);
        const GuardFd file(::open("/proc/self/exe", O_RDONLY | O_CLOEXEC));
        const std::vector<std::vector<int>> lists = {
            {read_end.get()}, {file.get(), file.get()}, {read_end.get(), file.get(), file.get()}};
        for (const std::vector<int>& list : lists) {
            g_autoptr(GUnixFDList) fds = g_unix_fd_list_new();
            for (const int fd : list) {
                g_unix_fd_list_append(fds, fd, nullptr);
            }
            GuardCall call;
            call.method = GuardMethod::Register;
            call.ide = sample_ide();
            const GuardVariant arguments = guard_call_arguments(call);
            g_autoptr(GError) error = nullptr;
            g_autoptr(GVariant) answer = g_dbus_connection_call_with_unix_fd_list_sync(
                connection_, kGuardBusName, kGuardObjectPath, kGuardInterface, "Register",
                arguments.get(), nullptr, G_DBUS_CALL_FLAGS_NONE, 5000, fds, nullptr, nullptr,
                &error);
            EXPECT_EQ(answer, nullptr);
        }
    }
    const std::vector<fake_guard::Call> received = guard_.calls();
    EXPECT_EQ(std::count_if(received.begin(), received.end(),
                            [](const fake_guard::Call& call) {
                                return call.method == "Register" && !call.refusal.empty();
                            }),
              4);
    client_.reset();
    guard_.leave(); // its registrations and crash pipes go; a new connection takes the name
    guard_.come_back();
    iterate_for(100);
    EXPECT_EQ(open_descriptors(), before);
}

TEST_F(GuardClientTest, CanGoWhileItsCallsAreUnanswered) {
    start();
    ASSERT_TRUE(client_->container_opened(sample_container()));
    client_->activity();
    barrier(); // the guard has answered before it leaves (LB-45)
    guard_.leave();
    guard_.hold_registers();
    guard_.come_back(); // its registration again, unanswered when it goes
    ASSERT_TRUE(iterate_until([this] { return calls("Register").size() == 2; }));
    client_.reset();
    iterate_for(200);
    EXPECT_EQ(log_, (std::vector<std::string>{"crash_pipe", "registered ide-1", "lost"}));
}

TEST_F(GuardClientTest, RegistersAgainWithWhatIsStillOpenWhenTheGuardComesBack) {
    start();
    ASSERT_TRUE(client_->container_opened(sample_container("0f3a7c1e")));
    ASSERT_TRUE(client_->container_opened(sample_container("1a2b3c4d")));
    client_->container_closed("1a2b3c4d");
    client_->set_work(true);
    barrier();
    const std::string first_pipe = link_of(pipes_[0]);
    guard_.leave();
    ASSERT_TRUE(iterate_until([this] { return logged("lost"); }));
    EXPECT_FALSE(client_->registered());
    client_->activity(); // dropped while the guard is gone
    guard_.come_back();
    ASSERT_TRUE(iterate_until([this] { return logged("registered ide-2"); }));
    barrier();
    // A new crash pipe, handed over while the one before was still open.
    ASSERT_EQ(pipes_.size(), 2u);
    EXPECT_NE(link_of(pipes_[1]), first_pipe);
    EXPECT_EQ(old_pipe_open_, (std::vector<bool>{true, true}));
    ASSERT_EQ(::write(pipes_[1], "again", 5), 5);
    EXPECT_EQ(guard_.read_pipe("ide-2", 5), "again");
    const std::vector<std::string> opened = calls("ContainerOpened");
    ASSERT_EQ(opened.size(), 3u);
    EXPECT_EQ(opened[2].rfind("('ide-2', {'file': ", 0), 0u);
    EXPECT_NE(opened[2].find("'digits': <'0f3a7c1e'>"), std::string::npos);
    EXPECT_EQ(calls("SetWork"), (std::vector<std::string>{"('ide-1', true)", "('ide-2', true)"}));
    EXPECT_TRUE(calls("Activity").empty());
}

TEST_F(GuardClientTest, CallsGuardLostOnceEachTimeTheGuardGoes) {
    start();
    guard_.leave();
    iterate_for(300);
    EXPECT_EQ(std::count(log_.begin(), log_.end(), "lost"), 1);
    guard_.come_back();
    ASSERT_TRUE(iterate_until([this] { return client_->registered(); }));
    guard_.leave();
    ASSERT_TRUE(
        iterate_until([this] { return std::count(log_.begin(), log_.end(), "lost") == 2; }));
    iterate_for(100);
    EXPECT_EQ(std::count(log_.begin(), log_.end(), "lost"), 2);
}

TEST_F(GuardClientTest, AContainerKeptForARefusedRegistrationIsRefusedToo) {
    guard_.refuse_next("Register", "not now");
    make_client();
    ASSERT_TRUE(client_->ping(5000)); // the IDE's check before an open starts the registration
    ASSERT_TRUE(client_->container_opened(sample_container())); // kept for the registration
    ASSERT_TRUE(iterate_until([this] { return !log_.empty(); }));
    iterate_for(100);
    EXPECT_EQ(log_,
              (std::vector<std::string>{"refused " + sample_container().digits + ": not now"}));
    EXPECT_FALSE(client_->registered());
    // Forgotten: the next registration does not send it.
    ASSERT_TRUE(client_->ping(5000));
    ASSERT_TRUE(iterate_until([this] { return client_->registered(); }));
    barrier();
    EXPECT_TRUE(calls("ContainerOpened").empty());
}

TEST_F(GuardClientTest, AGuardThatLeavesBeforeAnsweringTheRegistrationIsLostOnce) {
    guard_.hold_registers();
    make_client();
    ASSERT_TRUE(client_->ping(5000));
    ASSERT_TRUE(client_->container_opened(sample_container()));
    ASSERT_TRUE(iterate_until([this] { return calls("Register").size() == 1; }));
    guard_.leave(); // before it answers
    ASSERT_TRUE(iterate_until([this] { return logged("lost"); }));
    iterate_for(300);
    EXPECT_EQ(log_, std::vector<std::string>{"lost"});
}

TEST_F(GuardClientTest, ARegistrationGivenUpInFlightIsUnregisteredWhenItsAnswerComes) {
    make_client();
    ASSERT_TRUE(client_->ping(5000)); // starts the registration
    client_->unregister();            // before its answer
    ASSERT_TRUE(iterate_until([this] { return calls("Unregister").size() == 1; }));
    EXPECT_NE(calls("Unregister").front().find("ide-1"), std::string::npos);
    EXPECT_FALSE(client_->registered());
    ASSERT_TRUE(client_->ping(5000));
    ASSERT_TRUE(iterate_until([this] { return client_->registered(); }));
    barrier();
    EXPECT_EQ(calls("Unregister").size(), 1u);
    EXPECT_EQ(client_->id(), "ide-2");
}

// The IDE may destroy the client inside any event, and then still use what its handler holds.
TEST_F(GuardClientTest, MayBeDestroyedInsideEachOfItsEvents) {
    enum Which { CrashPipe, Registered, LockNow, Refused, Lost };
    for (const Which which : {CrashPipe, Registered, LockNow, Refused, Lost}) {
        SCOPED_TRACE(which);
        std::string seen;
        const std::string kept(200, 'k'); // the handler's own state, read after the reset
        const auto reset = [this, &seen, kept] {
            client_.reset();
            seen = kept;
        };
        GuardClientEvents on;
        // Each event holds its own copy of `reset` (and of `kept`), freed with the client.
        on.crash_pipe = [reset, which](int) {
            if (which == CrashPipe) {
                reset();
            }
        };
        on.registered = [reset, which] {
            if (which == Registered) {
                reset();
            }
        };
        on.lock_now = [reset](GuardLockReason, std::uint32_t) { reset(); };
        on.refused = [reset](const std::string&, const std::string&) { reset(); };
        on.guard_lost = [reset] { reset(); };
        client_ = std::make_unique<GuardClient>(connection_, ide_, std::move(on));
        ASSERT_TRUE(iterate_until([&] { return !client_ || client_->registered(); }));
        if (which == LockNow) {
            GuardSignal signal;
            signal.kind = GuardSignalKind::LockNow;
            signal.id = client_->id();
            signal.reason = GuardLockReason::Idle;
            guard_.emit(signal);
        } else if (which == Refused) {
            guard_.refuse_next("ContainerOpened", "no");
            ASSERT_TRUE(client_->container_opened(sample_container()));
        } else if (which == Lost) {
            guard_.leave();
        }
        ASSERT_TRUE(iterate_until([&] { return !client_; }));
        iterate_for(50);
        EXPECT_EQ(seen, kept);
        if (which == Lost) {
            guard_.come_back();
        }
    }
}

TEST_F(GuardClientTest, TellsTheGuardsRefusalOfThisIdeInsteadOfNotRunning) {
    guard_.refuse_next("Register", "its config_dir is not an absolute path");
    make_client();
    ASSERT_TRUE(iterate_until([this] { return calls("Register").size() == 1; }));
    iterate_for(100);
    const Status opened = client_->container_opened(sample_container());
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().message,
              std::string(kGuardRefusedIdeWords) + "its config_dir is not an absolute path");
}

TEST_F(GuardClientTest, PingNeverWaitsLongerThanItsMost) {
    guard_.hold_pings(true);
    make_client();
    const gint64 before = g_get_monotonic_time();
    const Status pinged = client_->ping(10000);
    const gint64 waited_ms = (g_get_monotonic_time() - before) / 1000;
    guard_.hold_pings(false);
    ASSERT_FALSE(pinged);
    EXPECT_EQ(pinged.error().message, kGuardNoAnswerReason);
    EXPECT_GE(waited_ms, kGuardPingMostMs - 50);
    EXPECT_LT(waited_ms, kGuardPingMostMs + 1500);
}

TEST_F(GuardClientTest, PingAnswersOrFailsWithinItsTime) {
    start();
    EXPECT_TRUE(client_->ping(5000));
    guard_.hold_pings(true);
    const gint64 asked = g_get_monotonic_time();
    const Status late = client_->ping(200);
    const gint64 waited_ms = (g_get_monotonic_time() - asked) / 1000;
    ASSERT_FALSE(late);
    EXPECT_EQ(late.error().message, kGuardNoAnswerReason);
    EXPECT_GE(waited_ms, 150);
    EXPECT_LT(waited_ms, 2000);
    guard_.hold_pings(false);
    guard_.leave();
    const Status gone = client_->ping(5000);
    ASSERT_FALSE(gone);
    EXPECT_EQ(gone.error().message, kGuardNotRunningReason);
}

} // namespace
} // namespace vermilion
