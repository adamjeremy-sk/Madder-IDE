// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's service with an IDE that ends: a program the test starts (test_ide.cpp)
// registers, opens the container and crashes through the real crash handler, and the guard writes
// its note into the container's folder, then locks it; or it ends while its container is checked,
// which the guard then locks all the same; or it stands beside the fixture's own.

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <string>

#include "apps/vermilion-guard/crash_note.h"
#include "child_ide.h"
#include "private_bus.h"
#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {
namespace {

TEST_F(ServiceTest, WritesTheNoteOfACrashedIdeIntoItsProjectThenLocksIt) {
    setup_.times.schedule_speed = 10;    // no idle lock meanwhile
    setup_.times.login_grace_ms = 60000; // nor a login check
    struct stat folder {};
    ASSERT_EQ(::stat(at("mount").c_str(), &folder), 0);
    fake_->set_property(container_.cleartext, "Block", "DeviceNumber",
                        g_variant_new_uint64(folder.st_dev)); // the note's check: the drive's own
    start_service();
    ChildIde ide(test_bus::private_bus_address(bus_), container_);
    ASSERT_TRUE(ide.started());
    ASSERT_TRUE(
        iterate_until([&ide] { return ide.said().find("opened\n") != std::string::npos; }, 10000))
        << ide.said();
    ASSERT_TRUE(iterate_until([this] { return !service_->watched().empty(); }, 10000));
    iterate_for(300); // its facts are read off the main loop: with no maps, no frame is placed
    ide.tell("crash");
    ASSERT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
    const int status = ide.wait();
    EXPECT_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == SIGSEGV) << status;
    EXPECT_EQ(service_->registrations(), 0u);
    // The note, written before the unmount, from the record and the maps it registered with.
    GDir* notes = g_dir_open(at("mount/.vermilion/crash").c_str(), 0, nullptr);
    ASSERT_NE(notes, nullptr);
    const char* name = g_dir_read_name(notes);
    const std::string note =
        name != nullptr ? bytes_of(std::string("mount/.vermilion/crash/") + name).value_or("") : "";
    g_dir_close(notes);
    EXPECT_NE(note.find("Version: 9.9-crash\n"), std::string::npos) << note;
    EXPECT_NE(note.find("Signal: SIGSEGV (11)\n"), std::string::npos) << note;
    EXPECT_NE(note.find("vermilion_guard_test_ide + 0x"), std::string::npos) << note;
    EXPECT_TRUE(tools_->ide_endings().empty()); // it had ended: there was nothing to end
}

// A crash note that cannot be written (here its place is not on the drive) is said in the guard's
// log, once, with the reason and no path of the project (S3c-3).
TEST_F(ServiceTest, LogsACrashNoteItCouldNotWrite) {
    setup_.times.schedule_speed = 10;
    setup_.times.login_grace_ms = 60000;
    struct stat folder {};
    ASSERT_EQ(::stat(at("mount").c_str(), &folder), 0);
    fake_->set_property(container_.cleartext, "Block", "DeviceNumber",
                        g_variant_new_uint64(folder.st_dev + 1)); // another device
    std::string log;
    const GLogFunc before = g_log_set_default_handler(
        [](const char*, GLogLevelFlags, const char* message, gpointer data) {
            static_cast<std::string*>(data)->append(message).append("\n");
        },
        &log);
    start_service();
    ChildIde ide(test_bus::private_bus_address(bus_), container_);
    EXPECT_TRUE(ide.started());
    EXPECT_TRUE(iterate_until([this] { return !service_->watched().empty(); }, 10000));
    ide.tell("crash");
    EXPECT_TRUE(iterate_until([this] { return service_->lock_jobs() == 1; }, 10000));
    EXPECT_TRUE(iterate_until([this] { return service_->lock_jobs() == 0; }, 10000));
    g_log_set_default_handler(before, nullptr);
    const std::string line = std::string("The crash note of the container 0f3a7c1e could not be ") +
                             "written: " + vermilion::kCrashNoteNotOnDriveReason + "\n";
    const std::size_t at_line = log.find(line);
    ASSERT_NE(at_line, std::string::npos) << log;
    EXPECT_EQ(log.find("could not be written", at_line + line.size()), std::string::npos) << log;
    EXPECT_EQ(log.find(root_), std::string::npos) << log;
}

// A container whose check with udisks ends after its IDE has ended is refused, and locked all the
// same: the IDE that opened it can no longer, and nothing else would (R2-5's M03).
TEST_F(ServiceTest, LocksAContainerWhoseCheckEndsAfterItsIdeEnded) {
    setup_.times.schedule_speed = 10;    // no idle lock meanwhile
    setup_.times.login_grace_ms = 60000; // nor a login check
    start_service();
    hold_udisks(); // the check waits
    ChildIde ide(test_bus::private_bus_address(bus_), container_);
    ASSERT_TRUE(ide.started());
    ASSERT_TRUE(iterate_until([this] { return service_->opening() == 1; }, 10000)) << ide.said();
    ide.tell("quit");
    EXPECT_EQ(ide.wait(), 0);
    ASSERT_TRUE(iterate_until([this] { return service_->registrations() == 0; }, 10000));
    release_udisks();
    EXPECT_TRUE(iterate_until([this] { return locked_by_udisks(); }, 10000));
}

// One opening belongs to one registration: another program that says it opened the project is
// refused, and nothing is locked under the IDE that has it when that one leaves (S3c-6).
TEST_F(ServiceTest, AnotherProgramCannotClaimAProjectAnIdeHasOpen) {
    setup_.times.schedule_speed = 10;
    setup_.times.login_grace_ms = 60000;
    setup_.times.login_recheck_ms = 100;
    start_service();
    ChildIde ide(test_bus::private_bus_address(bus_), container_);
    ASSERT_TRUE(ide.started());
    ASSERT_TRUE(iterate_until([this] { return !service_->watched().empty(); }, 10000));
    start_ide();
    ASSERT_TRUE(client_->container_opened(container_));
    EXPECT_TRUE(
        wait_for("refused 0f3a7c1e: Refused the guard's call ContainerOpened: it is open in "
                 "another IDE",
                 10000));
    client_->unregister();
    ASSERT_TRUE(iterate_until([this] { return service_->registrations() == 1; }, 10000));
    ASSERT_TRUE(iterate_until([this] { return service_->login_checks() >= 1; }, 10000));
    iterate_for(200);
    EXPECT_FALSE(locked_by_udisks());
    EXPECT_EQ(service_->watched(), std::vector<std::string>{"0f3a7c1e"});
}

} // namespace
} // namespace guard_test
