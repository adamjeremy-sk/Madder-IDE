// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the systemd user manager's calls against the fake user manager, and of the words
// given for a failed call.

#include "project/systemd_user.h"

#include <gio/gio.h>

#include <functional>
#include <string>
#include <vector>

#include "fake_systemd.h"
#include "project_test_util.h"

namespace {

using vermilion::Result;
using vermilion::Status;
using vermilion::SystemdUser;

class SystemdUserTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        make_folder("units");
        fake_ = std::make_unique<fake_systemd::FakeSystemd>(std::vector<std::string>{at("units")},
                                                            1000u);
        bus_ = fake_->connect_user();
        ASSERT_NE(bus_, nullptr);
    }

    void TearDown() override {
        g_clear_object(&bus_);
        fake_.reset();
        FolderTest::TearDown();
    }

    // The calls the fake received, each as "METHOD ARGUMENTS".
    std::vector<std::string> calls() const {
        std::vector<std::string> printed;
        for (const fake_systemd::Call& call : fake_->calls()) {
            printed.push_back(call.method + " " + call.arguments);
        }
        return printed;
    }

    std::unique_ptr<fake_systemd::FakeSystemd> fake_;
    GDBusConnection* bus_ = nullptr;
};

TEST_F(SystemdUserTest, CallsTheManagerWithItsArguments) {
    make_file("units/one.service", "[Service]\nExecStart=/bin/true\n");
    const SystemdUser systemd(bus_);
    EXPECT_TRUE(systemd.reload().is_ok());
    EXPECT_TRUE(systemd.enable_unit_files({"one.service"}).is_ok());
    EXPECT_TRUE(fake_->enabled("one.service"));
    EXPECT_TRUE(systemd.start_unit("one.service").is_ok());
    EXPECT_EQ(systemd.active_state("one.service").value(), "active");
    EXPECT_TRUE(systemd.stop_unit("one.service").is_ok());
    EXPECT_EQ(systemd.active_state("one.service").value(), "inactive");
    EXPECT_TRUE(systemd.disable_unit_files({"one.service"}).is_ok());
    EXPECT_FALSE(fake_->enabled("one.service"));
    EXPECT_EQ(calls(), (std::vector<std::string>{
                           "Reload ()",
                           "EnableUnitFiles (['one.service'], false, false)",
                           "StartUnit ('one.service', 'replace')",
                           "GetUnit ('one.service',)",
                           "StopUnit ('one.service', 'replace')",
                           "GetUnit ('one.service',)",
                           "DisableUnitFiles (['one.service'], false)",
                       }));
}

TEST_F(SystemdUserTest, GivesTheStateOfAUnitAsTheManagerHasIt) {
    const SystemdUser systemd(bus_);
    fake_->set_active_state("gvfs-metadata.service", "deactivating");
    EXPECT_EQ(systemd.active_state("gvfs-metadata.service").value(), "deactivating");
    fake_->set_active_state("gvfs-metadata.service", "failed");
    EXPECT_EQ(systemd.active_state("gvfs-metadata.service").value(), "failed");
}

TEST_F(SystemdUserTest, AUnitThatIsNotThereCountsAsStoppedAndDisabled) {
    const SystemdUser systemd(bus_);
    EXPECT_TRUE(systemd.stop_unit("none.service").is_ok());
    EXPECT_TRUE(systemd.disable_unit_files({"none.service"}).is_ok());
    EXPECT_EQ(systemd.active_state("none.service").value(), "inactive");
    const Status enabled = systemd.enable_unit_files({"none.service"});
    ASSERT_FALSE(enabled.is_ok());
    EXPECT_EQ(enabled.error().message,
              "systemd's EnableUnitFiles failed: Unit file none.service does not exist.");
    const Status started = systemd.start_unit("none.service");
    ASSERT_FALSE(started.is_ok());
    EXPECT_EQ(started.error().message, "systemd's StartUnit failed: Unit none.service not found.");
}

// Each call, made by the client, failing as the fake is told to.
struct FailingCall {
    const char* method;
    std::function<Status(const SystemdUser&)> make;
};

TEST_F(SystemdUserTest, AFailedCallGivesTheManagersWordsMadePrintable) {
    const std::vector<FailingCall> table = {
        {"Reload", [](const SystemdUser& s) { return s.reload(); }},
        {"EnableUnitFiles", [](const SystemdUser& s) { return s.enable_unit_files({"a"}); }},
        {"DisableUnitFiles", [](const SystemdUser& s) { return s.disable_unit_files({"a"}); }},
        {"StartUnit", [](const SystemdUser& s) { return s.start_unit("a"); }},
        {"StopUnit", [](const SystemdUser& s) { return s.stop_unit("a"); }},
        {"GetUnit",
         [](const SystemdUser& s) {
             const Result<std::string> state = s.active_state("a");
             return state ? vermilion::ok_status() : Status::err(state.error());
         }},
    };
    const SystemdUser systemd(bus_);
    for (const FailingCall& row : table) {
        fake_->fail_next(row.method, "org.freedesktop.DBus.Error.AccessDenied",
                         "Access denied\x01 to \xc3\xa9t\xc3\xa9");
        const Status status = row.make(systemd);
        ASSERT_FALSE(status.is_ok()) << row.method;
        EXPECT_EQ(status.error().message,
                  std::string("systemd's ") + row.method + " failed: Access denied? to ??t??")
            << row.method;
    }
    fake_->fail_next("Reload", "org.freedesktop.DBus.Error.Failed", std::string(300, 'w'));
    EXPECT_EQ(systemd.reload().error().message,
              "systemd's Reload failed: " + std::string(200, 'w'));
}

TEST_F(SystemdUserTest, SaysWhenNoManagerIsThereOrItDoesNotAnswer) {
    const SystemdUser quick(bus_, 200);
    fake_->hold_next("StartUnit");
    const gint64 before = g_get_monotonic_time();
    const Status late = quick.start_unit("a.service");
    const gint64 waited_ms = (g_get_monotonic_time() - before) / 1000;
    ASSERT_FALSE(late.is_ok());
    EXPECT_EQ(late.error().message, vermilion::kSystemdTimedOutReason);
    EXPECT_GE(waited_ms, 150);
    EXPECT_LT(waited_ms, 3000);
    fake_->leave_user_bus();
    const Status absent = quick.reload();
    ASSERT_FALSE(absent.is_ok());
    EXPECT_EQ(absent.error().message, vermilion::kNoSystemdReason);
}

// A GError of the D-Bus error `name`, as GDBus makes it from a remote error.
GError* remote_error(const char* name, const char* message) {
    return g_dbus_error_new_for_dbus_error(name, message);
}

TEST(BusFailureReasonTest, SortsTheErrorsOfAService) {
    struct Row {
        GError* error;
        std::string expected;
    };
    const std::vector<Row> table = {
        {remote_error("org.freedesktop.DBus.Error.ServiceUnknown", "x"), "gone"},
        {remote_error("org.freedesktop.DBus.Error.NameHasNoOwner", "x"), "gone"},
        {remote_error("org.freedesktop.DBus.Error.Spawn.ServiceNotFound", "x"), "gone"},
        {g_error_new_literal(G_IO_ERROR, G_IO_ERROR_CLOSED, "closed"), "gone"},
        {g_error_new_literal(G_IO_ERROR, G_IO_ERROR_TIMED_OUT, "x"), "late"},
        {remote_error("org.freedesktop.DBus.Error.NoReply", "x"), "late"},
        {remote_error("org.freedesktop.login1.NoSuchUser", "No user 7."),
         "logind's GetUser failed: No user 7."},
        {remote_error("org.freedesktop.DBus.Error.Failed", ""), "logind's GetUser failed"},
        {g_error_new_literal(G_IO_ERROR, G_IO_ERROR_FAILED, "local\ttrouble"),
         "logind's GetUser failed: local?trouble"},
    };
    for (const Row& row : table) {
        EXPECT_EQ(vermilion::bus_failure_reason(row.error, "logind", "GetUser", "gone", "late"),
                  row.expected);
        g_error_free(row.error);
    }
}

} // namespace
