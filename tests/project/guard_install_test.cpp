// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's install and uninstall against the fake user manager and logind's linger,
// in a temporary folder standing in for the home and /usr/lib, and of the system bus's socket.

#include "project/guard_install.h"

#include <gio/gio.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "core/settings_file.h"
#include "fake_systemd.h"
#include "private_bus.h"
#include "project/guard_client.h"
#include "project/guard_install_lock.h"
#include "project/system_bus.h"
#include "project_test_util.h"

namespace {

using vermilion::GuardInstallBuses;
using vermilion::GuardInstallPlaces;
using vermilion::Status;

const std::string kUid = std::to_string(::getuid());

class GuardInstallTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        places_.packaged_unit = at("usr/vermilion-guard.service");
        places_.unit_folder = at("home/.local/share/systemd/user");
        places_.guard_program = program("bin/vermilion-guard");
        places_.state_path = at("state/vermilion/state.ini");
        places_.uid = ::getuid();
        places_.lock_path = at("run/vermilion/guard-install.lock");
        fake_ = std::make_unique<fake_systemd::FakeSystemd>(
            std::vector<std::string>{places_.unit_folder, at("usr")}, ::getuid());
        buses_.user = fake_->connect_user();
        buses_.system = fake_->connect_system();
        ASSERT_NE(buses_.user, nullptr);
        ASSERT_NE(buses_.system, nullptr);
    }

    void TearDown() override {
        g_clear_object(&buses_.user);
        g_clear_object(&buses_.system);
        fake_.reset();
        FolderTest::TearDown();
    }

    // An executable file at `name`, standing in for the guard's program; its path.
    std::string program(const std::string& name) const {
        make_file(name, "#!/bin/sh\n");
        EXPECT_EQ(::chmod(at(name).c_str(), 0755), 0);
        return at(name);
    }

    // The calls the fake received, each as "BUS METHOD ARGUMENTS".
    std::vector<std::string> calls() const {
        std::vector<std::string> printed;
        for (const fake_systemd::Call& call : fake_->calls()) {
            printed.push_back(call.bus + " " + call.method + " " + call.arguments);
        }
        return printed;
    }

    // The linger record in state.ini.
    std::string record() const {
        vermilion::SettingsFile state(places_.state_path);
        state.load();
        return state.get_string(vermilion::kGuardLingerGroup, vermilion::kGuardLingerKey, "<none>");
    }

    const std::string unit_ = "home/.local/share/systemd/user/vermilion-guard.service";
    GuardInstallPlaces places_;
    GuardInstallBuses buses_;
    std::unique_ptr<fake_systemd::FakeSystemd> fake_;
};

const std::vector<std::string> kInstallCalls = {
    "user Reload ()",
    "user EnableUnitFiles (['vermilion-guard.service'], false, false)",
    "user Reload ()",
    "user StartUnit ('vermilion-guard.service', 'replace')",
    "system GetUser (" + kUid + ",)",
};

TEST_F(GuardInstallTest, WritesEnablesAndStartsTheUnitThenTurnsLingerOnAndRecordsIt) {
    const Status installed = vermilion::install_guard(buses_, places_);
    ASSERT_TRUE(installed.is_ok()) << installed.error().message;
    EXPECT_EQ(text_of(unit_), vermilion::guard_unit_text(places_.guard_program).value());
    EXPECT_EQ(mode_of(unit_), 0644u);
    EXPECT_EQ(names_in("home/.local/share/systemd/user"),
              std::vector<std::string>{"vermilion-guard.service"});
    std::vector<std::string> expected = kInstallCalls;
    expected.push_back("system SetUserLinger (" + kUid + ", true, false)");
    EXPECT_EQ(calls(), expected);
    EXPECT_TRUE(fake_->enabled(vermilion::kGuardUnitName));
    EXPECT_EQ(fake_->active_state(vermilion::kGuardUnitName), "active");
    EXPECT_TRUE(fake_->linger());
    EXPECT_EQ(record(), "ours");
}

// systemd needs neither ~/.local nor ~/.local/share readable by others; only the unit's own folder.
TEST_F(GuardInstallTest, MakesTheUnitFoldersParentsForThePersonAlone) {
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    for (const char* parent :
         {"home", "home/.local", "home/.local/share", "home/.local/share/systemd"}) {
        EXPECT_EQ(mode_of(parent) & 077, 0u) << parent;
    }
    EXPECT_EQ(mode_of("home/.local/share/systemd/user") & 0700, 0700u);
    EXPECT_NE(mode_of("home/.local/share/systemd/user") & 005, 0u); // the manager reads it
}

// A person with no logind User object (no session and no linger: an IDE started outside a login,
// su, some containers): GetUser says NoSuchUser, which is linger off.
TEST_F(GuardInstallTest, ANoSuchUserIsLingerOff) {
    places_.uid = ::getuid() + 1; // the fake knows only getuid()
    const Status installed = vermilion::install_guard(buses_, places_);
    ASSERT_TRUE(installed.is_ok()) << installed.error().message;
    EXPECT_EQ(calls().back(),
              "system SetUserLinger (" + std::to_string(::getuid() + 1) + ", true, false)");
    EXPECT_EQ(record(), "ours");
}

// A guard unpacked into a project's drive would hold that drive busy for ever.
TEST_F(GuardInstallTest, RefusesAGuardProgramOnADriveThatUdisksMounted) {
    const std::string user = g_get_user_name();
    for (const std::string& path :
         {"/media/" + user + "/0f3a7c1e/vermilion-guard", "/run/media/" + user + "/d/bin/g",
          "/media/" + user + "/../" + user + "/x/vermilion-guard"}) {
        EXPECT_TRUE(vermilion::is_on_a_mounted_drive(path, user)) << path;
    }
    for (const std::string& path : {std::string("/usr/bin/vermilion-guard"),
                                    "/media/" + user + "x/d/g", "/home/" + user + "/g"}) {
        EXPECT_FALSE(vermilion::is_on_a_mounted_drive(path, user)) << path;
    }
}

TEST_F(GuardInstallTest, UsesThePackagedUnitWhenThereIsOne) {
    make_file("usr/vermilion-guard.service", "the package's unit");
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    EXPECT_FALSE(std::filesystem::exists(at("home")));
    EXPECT_EQ(text_of("usr/vermilion-guard.service"), "the package's unit");
    std::vector<std::string> expected = kInstallCalls;
    expected.push_back("system SetUserLinger (" + kUid + ", true, false)");
    EXPECT_EQ(calls(), expected);
    EXPECT_EQ(fake_->active_state(vermilion::kGuardUnitName), "active");
}

// A unit of ours left in ~/.local/share/systemd/user would shadow the packaged one: removed when
// its text is exactly ours (step 7's builder), kept when the person changed it.
TEST_F(GuardInstallTest, RemovesAStaleUnitOfOursWhenThePackagedOneIsThere) {
    make_file(unit_, vermilion::guard_unit_text(places_.guard_program).value());
    make_file("usr/vermilion-guard.service", "the package's unit");
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    EXPECT_FALSE(std::filesystem::exists(at(unit_)));
    make_file(unit_, "a unit the person wrote");
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    EXPECT_EQ(text_of(unit_), "a unit the person wrote");
}

TEST_F(GuardInstallTest, LeavesLingerTheyTurnedOnThemselvesAlone) {
    fake_->set_linger(true);
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    EXPECT_EQ(calls(), kInstallCalls);
    EXPECT_TRUE(fake_->linger());
    EXPECT_FALSE(std::filesystem::exists(places_.state_path));
}

TEST_F(GuardInstallTest, ReplacesALinkAndAnOlderUnitWithoutWritingThroughTheLink) {
    make_file("elsewhere.service", "not to be touched");
    make_link(unit_, at("elsewhere.service"));
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    EXPECT_FALSE(is_link(unit_));
    EXPECT_TRUE(vermilion::is_guard_unit_text(text_of(unit_)));
    EXPECT_EQ(text_of("elsewhere.service"), "not to be touched");
    places_.guard_program = program("moved/vermilion-guard");
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    EXPECT_EQ(text_of(unit_), vermilion::guard_unit_text(at("moved/vermilion-guard")).value());
}

// An update that moved the guard's program: the guard running the old one is replaced.
TEST_F(GuardInstallTest, RestartsTheGuardWhenItRewritesTheUnitWithAnotherProgram) {
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    const std::size_t before = calls().size();
    places_.guard_program = program("new/vermilion-guard");
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    const std::vector<std::string> all = calls();
    std::vector<std::string> expected = kInstallCalls;
    expected[3] = "user RestartUnit ('vermilion-guard.service', 'replace')";
    EXPECT_EQ(std::vector<std::string>(all.begin() + static_cast<long>(before), all.end()),
              expected);
    EXPECT_EQ(fake_->active_state(vermilion::kGuardUnitName), "active");
    EXPECT_EQ(std::count(all.begin(), all.end(), kInstallCalls[3]), 2);
}

// A ping that found a guard of another protocol version: the IDE installs again with a restart.
TEST_F(GuardInstallTest, RestartsTheGuardWhenAPingFoundAnotherVersion) {
    using vermilion::GuardStart;
    EXPECT_EQ(
        vermilion::guard_start_after(Status::err(vermilion::Error{vermilion::kGuardVersionReason})),
        GuardStart::Restart);
    EXPECT_EQ(vermilion::guard_start_after(vermilion::ok_status()), GuardStart::IfStopped);
    EXPECT_EQ(vermilion::guard_start_after(Status::err(vermilion::Error{"no guard"})),
              GuardStart::IfStopped);
    make_file("usr/vermilion-guard.service", "the package's unit");
    fake_->set_linger(true);
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    ASSERT_TRUE(vermilion::install_guard(buses_, places_, GuardStart::Restart).is_ok());
    std::vector<std::string> expected = kInstallCalls;
    expected.insert(expected.end(), kInstallCalls.begin(), kInstallCalls.end());
    expected[kInstallCalls.size() + 3] = "user RestartUnit ('vermilion-guard.service', 'replace')";
    EXPECT_EQ(calls(), expected);
}

TEST_F(GuardInstallTest, RefusesAGuardProgramThatIsMissingOrCannotRunBeforeAnyCall) {
    make_file("bin/not-executable", "#!/bin/sh\n");
    make_folder("bin/a-folder");
    for (const std::string& path :
         {at("bin/missing"), at("bin/not-executable"), at("bin/a-folder")}) {
        places_.guard_program = path;
        const Status installed = vermilion::install_guard(buses_, places_);
        ASSERT_FALSE(installed.is_ok()) << path;
        EXPECT_EQ(installed.error().message, std::string("Could not start Vermilion's guard: ") +
                                                 vermilion::kGuardProgramReason)
            << path;
    }
    EXPECT_FALSE(std::filesystem::exists(at(unit_)));
    EXPECT_TRUE(calls().empty());
}

// StartUnit answers once the start is queued: the install waits until the guard answers Ping.
TEST_F(GuardInstallTest, WaitsForTheStartedGuardToAnswerAndSaysWhenItDoesNot) {
    buses_.guard_wait_ms = 300;
    fake_->set_guard_starts(false);
    const Status installed = vermilion::install_guard(buses_, places_);
    ASSERT_FALSE(installed.is_ok());
    EXPECT_EQ(installed.error().message,
              std::string("Could not start Vermilion's guard: ") + vermilion::kGuardSilentReason);
    EXPECT_EQ(calls(), std::vector<std::string>(kInstallCalls.begin(), kInstallCalls.end() - 1));
    fake_->set_guard_starts(true);
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
}

TEST_F(GuardInstallTest, RefusesAGuardPathThatAUnitCannotNameBeforeAnyCall) {
    places_.guard_program = at("a\"b/vermilion-guard");
    const Status installed = vermilion::install_guard(buses_, places_);
    ASSERT_FALSE(installed.is_ok());
    EXPECT_EQ(installed.error().message,
              std::string("Could not start Vermilion's guard: ") + vermilion::kGuardPathReason);
    EXPECT_FALSE(std::filesystem::exists(at("home")));
    EXPECT_TRUE(calls().empty());
}

// Each row fails one call; every row fails, so each starts where the rows before left the fake:
// linger still off and no record.
TEST_F(GuardInstallTest, StopsAtTheFirstCallThatFailsAndSaysWhich) {
    struct Row {
        const char* method;
        const char* who;
    };
    for (const Row& row :
         {Row{"Reload", "systemd"}, Row{"EnableUnitFiles", "systemd"}, Row{"StartUnit", "systemd"},
          Row{"GetUser", "logind"}, Row{"SetUserLinger", "logind"}}) {
        fake_->fail_next(row.method, "org.freedesktop.DBus.Error.AccessDenied", "Access denied");
        const Status installed = vermilion::install_guard(buses_, places_);
        ASSERT_FALSE(installed.is_ok()) << row.method;
        EXPECT_EQ(installed.error().message, std::string("Could not start Vermilion's guard: ") +
                                                 row.who + "'s " + row.method +
                                                 " failed: Access denied");
        const std::vector<fake_systemd::Call> made = fake_->calls();
        ASSERT_FALSE(made.empty());
        EXPECT_EQ(made.back().method, row.method);
        EXPECT_NE(record(), "ours") << row.method; // a refused SetUserLinger clears its record
        EXPECT_FALSE(fake_->linger()) << row.method;
    }
}

TEST_F(GuardInstallTest, LingerIsNotTurnedOnWhenItsRecordCannotBeSaved) {
    make_file("state/vermilion", "a file where state.ini's folder should be");
    const Status installed = vermilion::install_guard(buses_, places_);
    ASSERT_FALSE(installed.is_ok());
    EXPECT_EQ(calls(), kInstallCalls);
    EXPECT_FALSE(fake_->linger());
}

TEST_F(GuardInstallTest, ALateSetUserLingerKeepsItsRecordSoUninstallTurnsLingerOff) {
    buses_.timeout_ms = 300;
    fake_->hold_next("SetUserLinger");
    const Status installed = vermilion::install_guard(buses_, places_);
    ASSERT_FALSE(installed.is_ok());
    EXPECT_EQ(installed.error().message, std::string("Could not start Vermilion's guard: ") +
                                             vermilion::kLogindTimedOutReason);
    EXPECT_EQ(record(), "ours");
    fake_->set_linger(true); // logind turned it on after the IDE stopped waiting
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    ASSERT_TRUE(vermilion::uninstall_guard(buses_, places_).is_ok());
    EXPECT_FALSE(fake_->linger());
    EXPECT_EQ(record(), "");
}

TEST_F(GuardInstallTest, SaysWhenThereIsNoUserManager) {
    fake_->leave_user_bus();
    const Status installed = vermilion::install_guard(buses_, places_);
    ASSERT_FALSE(installed.is_ok());
    EXPECT_EQ(installed.error().message,
              std::string("Could not start Vermilion's guard: ") + vermilion::kNoSystemdReason);
}

// Two IDEs: one adds a first encrypted project while another removes the last.
TEST_F(GuardInstallTest, RunsOneInstallOrUninstallAtATime) {
    places_.lock_wait_ms = 200;
    {
        const vermilion::GuardInstallLock other(places_.lock_path, 0); // another IDE's
        ASSERT_TRUE(other.held());
        EXPECT_EQ(mode_of("run/vermilion") & 077, 0u);
        const Status installed = vermilion::install_guard(buses_, places_);
        ASSERT_FALSE(installed.is_ok());
        EXPECT_EQ(installed.error().message, std::string("Could not start Vermilion's guard: ") +
                                                 vermilion::kGuardInstallBusyReason);
        const Status removed = vermilion::uninstall_guard(buses_, places_);
        ASSERT_FALSE(removed.is_ok());
        EXPECT_EQ(removed.error().message, std::string("Could not stop Vermilion's guard: ") +
                                               vermilion::kGuardInstallBusyReason);
        EXPECT_TRUE(calls().empty());
    }
    places_.lock_wait_ms = 5000;
    auto other = std::make_unique<vermilion::GuardInstallLock>(places_.lock_path, 0);
    std::thread later([&other] {
        g_usleep(300 * 1000);
        other.reset(); // the other IDE is done
    });
    const gint64 before = g_get_monotonic_time();
    const Status installed = vermilion::install_guard(buses_, places_);
    later.join();
    EXPECT_TRUE(installed.is_ok()) << installed.error().message;
    EXPECT_GE(g_get_monotonic_time() - before, 250 * 1000);
}

TEST_F(GuardInstallTest, UninstallUndoesItAll) {
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    const std::size_t before = calls().size();
    const Status removed = vermilion::uninstall_guard(buses_, places_);
    ASSERT_TRUE(removed.is_ok()) << removed.error().message;
    const std::vector<std::string> all = calls();
    EXPECT_EQ(std::vector<std::string>(all.begin() + static_cast<long>(before), all.end()),
              (std::vector<std::string>{
                  "user StopUnit ('vermilion-guard.service', 'replace')",
                  "user DisableUnitFiles (['vermilion-guard.service'], false)",
                  "user Reload ()",
                  "system SetUserLinger (" + kUid + ", false, false)",
              }));
    EXPECT_FALSE(std::filesystem::exists(at(unit_)));
    EXPECT_FALSE(fake_->enabled(vermilion::kGuardUnitName));
    EXPECT_EQ(fake_->active_state(vermilion::kGuardUnitName), "inactive");
    EXPECT_FALSE(fake_->linger());
    EXPECT_EQ(record(), "");
}

TEST_F(GuardInstallTest, UninstallKeepsWhatIsNotVermilions) {
    fake_->set_linger(true);
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    const std::string theirs = text_of(unit_) + "Environment=MINE=1\n";
    make_file(unit_, theirs);
    ASSERT_TRUE(vermilion::uninstall_guard(buses_, places_).is_ok());
    EXPECT_EQ(text_of(unit_), theirs);
    EXPECT_TRUE(fake_->linger());
    for (const std::string& call : calls()) {
        EXPECT_EQ(call.find("SetUserLinger"), std::string::npos) << call;
    }
}

TEST_F(GuardInstallTest, UninstallKeepsALinkEvenToTheUnitItWrites) {
    make_file("elsewhere.service", vermilion::guard_unit_text(places_.guard_program).value());
    make_link(unit_, at("elsewhere.service"));
    ASSERT_TRUE(vermilion::uninstall_guard(buses_, places_).is_ok());
    EXPECT_TRUE(is_link(unit_));
    EXPECT_TRUE(std::filesystem::exists(at("elsewhere.service")));
}

TEST_F(GuardInstallTest, UninstallOfNothingInstalledSucceeds) {
    const Status removed = vermilion::uninstall_guard(buses_, places_);
    ASSERT_TRUE(removed.is_ok()) << removed.error().message;
    EXPECT_EQ(calls(), (std::vector<std::string>{
                           "user StopUnit ('vermilion-guard.service', 'replace')",
                           "user DisableUnitFiles (['vermilion-guard.service'], false)",
                           "user Reload ()",
                       }));
}

TEST_F(GuardInstallTest, UninstallStopsAtAFailureAndKeepsTheRecord) {
    ASSERT_TRUE(vermilion::install_guard(buses_, places_).is_ok());
    fake_->fail_next("DisableUnitFiles", "org.freedesktop.DBus.Error.Failed", "No.");
    const Status removed = vermilion::uninstall_guard(buses_, places_);
    ASSERT_FALSE(removed.is_ok());
    EXPECT_EQ(removed.error().message,
              "Could not stop Vermilion's guard: systemd's DisableUnitFiles failed: No.");
    EXPECT_TRUE(std::filesystem::exists(at(unit_)));
    EXPECT_TRUE(fake_->linger());
    EXPECT_EQ(record(), "ours");
    ASSERT_TRUE(vermilion::uninstall_guard(buses_, places_).is_ok());
    EXPECT_FALSE(fake_->linger());
}

// connect_system_bus() gives null when no socket answers, and a session may have no user bus.
TEST_F(GuardInstallTest, ABusThatIsNotThereIsAPlainReasonNeverACrash) {
    GuardInstallBuses none;
    const Status installed = vermilion::install_guard(none, places_);
    ASSERT_FALSE(installed.is_ok());
    EXPECT_EQ(installed.error().message,
              std::string("Could not start Vermilion's guard: ") + vermilion::kNoSystemdReason);
    const Status removed = vermilion::uninstall_guard(none, places_);
    ASSERT_FALSE(removed.is_ok());
    EXPECT_EQ(removed.error().message,
              std::string("Could not stop Vermilion's guard: ") + vermilion::kNoSystemdReason);
    GuardInstallBuses no_system = buses_;
    no_system.system = nullptr;
    const Status started = vermilion::install_guard(no_system, places_);
    ASSERT_FALSE(started.is_ok());
    EXPECT_EQ(started.error().message,
              std::string("Could not start Vermilion's guard: ") + vermilion::kNoLogindReason);
    EXPECT_EQ(calls(), std::vector<std::string>(kInstallCalls.begin(), kInstallCalls.end() - 1));
    EXPECT_EQ(vermilion::SystemdUser(nullptr).reload().error().message,
              vermilion::kNoSystemdReason);
    EXPECT_EQ(vermilion::bus_failure_reason(nullptr, "logind", "GetUser", "absent", "late"),
              "logind's GetUser failed");
}

// A bus that takes the connection and never answers (stopped, wedged) is given up in time.
TEST_F(GuardInstallTest, GivesUpOnASystemBusThatNeverAnswers) {
    const std::string socket = at("silent_bus_socket");
    const int listening = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    ASSERT_LT(socket.size(), sizeof address.sun_path);
    std::memcpy(address.sun_path, socket.c_str(), socket.size() + 1);
    ASSERT_EQ(::bind(listening, reinterpret_cast<const sockaddr*>(&address), sizeof address), 0);
    ASSERT_EQ(::listen(listening, 4), 0);
    const gint64 before = g_get_monotonic_time();
    EXPECT_EQ(vermilion::connect_system_bus({socket}, 300), nullptr);
    const gint64 waited_ms = (g_get_monotonic_time() - before) / 1000;
    EXPECT_GE(waited_ms, 250);
    EXPECT_LT(waited_ms, 3000);
    ::close(listening);
}

// The fakes' buses: GTestDBus set DBUS_SESSION_BUS_ADDRESS and unset DISPLAY while GLib's threads
// ran (R1d-12); the test's own daemon touches neither, and leaves nothing behind.
TEST(PrivateBus, ServesWithoutChangingTheEnvironmentAndLeavesNothing) {
    const std::string address_before = g_getenv("DBUS_SESSION_BUS_ADDRESS") != nullptr
                                           ? g_getenv("DBUS_SESSION_BUS_ADDRESS")
                                           : "<unset>";
    const bool display_before = g_getenv("DISPLAY") != nullptr;
    test_bus::PrivateBus* bus = test_bus::private_bus_up();
    const std::string address = test_bus::private_bus_address(bus);
    ASSERT_EQ(address.rfind("unix:path=", 0), 0u) << address;
    const std::string folder = address.substr(10, address.rfind('/') - 10);
    g_autoptr(GDBusConnection) connection = g_dbus_connection_new_for_address_sync(
        address.c_str(),
        static_cast<GDBusConnectionFlags>(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT |
                                          G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION),
        nullptr, nullptr, nullptr);
    EXPECT_NE(connection, nullptr);
    EXPECT_EQ(g_getenv("DBUS_SESSION_BUS_ADDRESS") != nullptr
                  ? std::string(g_getenv("DBUS_SESSION_BUS_ADDRESS"))
                  : "<unset>",
              address_before);
    EXPECT_EQ(g_getenv("DISPLAY") != nullptr, display_before);
    g_dbus_connection_close_sync(connection, nullptr, nullptr);
    test_bus::private_bus_down(bus);
    EXPECT_FALSE(std::filesystem::exists(folder)) << folder;
}

TEST_F(GuardInstallTest, ReachesTheSystemBusOnlyAtItsFixedSocket) {
    const std::string text = fake_->system_address(); // "unix:path=/tmp/dbus-...,guid=..."
    ASSERT_EQ(text.rfind("unix:path=", 0), 0u) << text;
    const std::string socket = text.substr(10, text.find(',') - 10);
    // Neither socket is there: nothing else is tried (the environment is not changed to show
    // that DBUS_SYSTEM_BUS_ADDRESS is never read: GLib's threads run).
    EXPECT_EQ(vermilion::connect_system_bus({at("run"), at("var/run")}), nullptr);
    const vermilion::SystemBus bus = vermilion::connect_system_bus({at("run"), socket});
    ASSERT_NE(bus, nullptr);
    GuardInstallBuses buses = buses_;
    buses.system = bus.get();
    fake_->set_linger(true);
    ASSERT_TRUE(vermilion::install_guard(buses, places_).is_ok());
    EXPECT_EQ(calls().back(), "system GetUser (" + kUid + ",)");
}

} // namespace
