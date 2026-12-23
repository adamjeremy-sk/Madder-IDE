// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's service end to end in the test's process: a private session bus, a fake logind, the
// lock tests' container on the fake udisks, and a GuardClient as the IDE.

#pragma once

#include <gio/gio.h>

#include <memory>
#include <string>
#include <vector>

#include "apps/vermilion-guard/guard_service.h"
#include "fake_logind.h"
#include "lock_fixture.h"
#include "private_bus.h"
#include "project/guard_client.h"

namespace guard_test {

// The service's times for the tests: the schedule's clock 200 times as fast (the default 5 lock
// minutes pass in 1.5 s, the countdown in 150 ms), the setting waited for 100 ms, answers waited
// for 300 ms (200 ms at sleep), the login check after 200 ms, the store written at most every 50
// ms, and kShortTimes.
vermilion::GuardTimes short_guard_times();

// An idle source the test makes for any kind: it starts at once and, as X11's does, gives the time
// it started as its last input until the test moves it.
class FakeIdleSource final : public vermilion::IdleSource {
public:
    vermilion::IdleKind kind() const override { return vermilion::IdleKind::X11; }
    void start(vermilion::IdleSourceEvents events) override;
    bool working() const override { return working_; }
    std::int64_t last_input_us(std::int64_t) const override { return last_input_us_; }

private:
    vermilion::IdleSourceEvents events_;
    bool working_ = false;
    std::int64_t last_input_us_ = 0;
};

// Each test gets LockTest's container, a session bus of its own for the guard, a fake logind, and
// a service made by start_service() from setup_ (which the test may change first): the fake
// tools, no user manager, idle sources made as FakeIdleSource. start_ide() makes a GuardClient in
// this process as the IDE; its events go into log_ as "countdown SECONDS NAMES", "cancelled",
// "lock_now REASON", "locked DIGITS yes|no MESSAGE", "cover" and "refused DIGITS: REASON", and it
// answers LockNow at once while answer_ is true.
class ServiceTest : public LockTest {
protected:
    void SetUp() override;
    void TearDown() override;

    void start_service();
    // Makes the IDE of `ide` (its pid and folders are the client's own), and waits until the
    // guard has registered it.
    void start_ide(vermilion::GuardIde ide = {});
    // Tells the guard that the fixture's container is open, and waits until it watches it.
    void open_container();
    // Waits until a line of log_ starts with `line`, at most `ms`.
    bool wait_for(const std::string& line, int ms = 20000);
    bool logged(const std::string& line) const; // a line of log_ starts with it
    // The calls udisks got for the container's cleartext device since SetUp(), as calls_on().
    std::vector<std::string> cleartext_calls() const { return calls_on(container_.cleartext); }
    bool locked_by_udisks() const; // udisks got Encrypted.Lock for the container's loop
    // How many Unmounts udisks got for the container since SetUp(), forced ones apart.
    long unmounts() const;
    // A new session of the person, as logind announces it: a login check.
    void new_session(const std::string& id);
    // Calls `method` of the guard from another connection than the IDE's, with `arguments`
    // (floating) and `fds` (may be null), and gives the error's message, or "" when it succeeded.
    std::string raw_call(const char* method, GVariant* arguments, GUnixFDList* fds);

    test_bus::PrivateBus* bus_ = nullptr;
    GDBusConnection* guard_bus_ = nullptr; // the guard's connection
    GDBusConnection* ide_bus_ = nullptr;   // the IDE's
    GDBusConnection* other_bus_ = nullptr; // another program's
    std::unique_ptr<fake_logind::FakeLogind> logind_;
    GDBusConnection* system_bus_ = nullptr; // to the fake logind
    vermilion::GuardServiceSetup setup_;
    std::unique_ptr<vermilion::GuardService> service_;
    std::unique_ptr<vermilion::GuardClient> client_;
    bool answer_ = true;
    std::uint32_t last_serial_ = 0; // of the last LockNow
    std::vector<std::string> log_;
};

} // namespace guard_test
