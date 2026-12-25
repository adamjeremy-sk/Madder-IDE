// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a container's facts checked with udisks before the guard trusts them, on the lock
// tests' container on the fake udisks, and a container kept inside another refused.

#include <gtest/gtest.h>

#include <unistd.h>

#include <functional>
#include <string>

#include "apps/vermilion-guard/container_check.h"
#include "lock_fixture.h"

namespace guard_test {
namespace {

using vermilion::GuardContainer;

TEST_F(LockTest, AContainerIsTakenOnlyWhenUdisksShowsItAsGiven) {
    EXPECT_TRUE(vermilion::check_container_with_udisks(container_, *client_, ::getuid()));
    const std::pair<std::function<void(GuardContainer&)>, const char*> rows[] = {
        {[](GuardContainer& c) { c.digits = "0f3a7c1f"; }, "its file is not named by its digits"},
        {[](GuardContainer& c) { c.inode += 1; }, "its loop does not hold its file"},
        {[](GuardContainer& c) { c.loop = fake_udisks::kBlocks + "loop9"; },
         "udisks could not be asked"},
        {[](GuardContainer& c) { c.cleartext = fake_udisks::kBlocks + "sda1"; },
         "its cleartext device or file system is not its loop's"},
        {[](GuardContainer& c) { c.filesystem = fake_udisks::kBlocks + "sda1"; },
         "its cleartext device or file system is not its loop's"},
        {[this](GuardContainer& c) { c.mount = at("elsewhere"); },
         "its file system is not mounted at its mount point"},
        {[](GuardContainer& c) { c.fs_uuid = "11111111-2222-4333-8444-555555555555"; },
         "its fs_uuid is not its file system's"},
        {[](GuardContainer& c) { c.fs_uuid.clear(); }, "its fs_uuid is not its file system's"},
    };
    for (const auto& [change, reason] : rows) {
        GuardContainer container = container_;
        change(container);
        const vermilion::Status checked =
            vermilion::check_container_with_udisks(container, *client_, ::getuid());
        ASSERT_FALSE(checked) << reason;
        EXPECT_EQ(checked.error().message.rfind(
                      std::string("Refused the guard's call ContainerOpened: ") + reason, 0),
                  0u)
            << checked.error().message;
        EXPECT_EQ(checked.error().message.find(root_), std::string::npos);
    }
}

// A container whose file is on the drive of another of the person's open containers (registered or
// not) is refused: a project is never kept inside another (R1f-4 (c), refused by Adam's decision
// of 2026-12-21). Here the other's drive is the device the test's folder is on.
TEST_F(LockTest, AContainerKeptInsideAnotherOpenOneIsRefused) {
    const std::string outer = fake_->add_loop(fake_udisks::bytes_of(at("1a2b3c4d.madder")));
    const auto cleartext = client_->unlock(outer, fake_udisks::kPassphrase);
    ASSERT_TRUE(cleartext.is_ok());
    EXPECT_TRUE(vermilion::check_container_with_udisks(container_, *client_, ::getuid()));
    fake_->set_property(cleartext.value(), "Block", "DeviceNumber",
                        g_variant_new_uint64(container_.device));
    const vermilion::Status checked =
        vermilion::check_container_with_udisks(container_, *client_, ::getuid());
    ASSERT_FALSE(checked);
    EXPECT_EQ(checked.error().message, "Refused the guard's call ContainerOpened: its file is "
                                       "inside another open encrypted project");
    // Another account's open container is not the person's.
    fake_->set_property(outer, "Loop", "SetupByUID", g_variant_new_uint32(::getuid() + 1));
    EXPECT_TRUE(vermilion::check_container_with_udisks(container_, *client_, ::getuid()));
}

// Another of the person's open containers that udisks answers for but whose file system cannot be
// told (here its IdUUID is no text): whether the project lies in it is not known, so it is refused,
// never taken as in none (R3-7's N4).
TEST_F(LockTest, AContainerIsRefusedWhileAnotherOpenOneCannotBeLookedAt) {
    const std::string outer = fake_->add_loop(fake_udisks::bytes_of(at("1a2b3c4d.madder")));
    const auto cleartext = client_->unlock(outer, fake_udisks::kPassphrase);
    ASSERT_TRUE(cleartext.is_ok());
    fake_->set_property(cleartext.value(), "Block", "DeviceNumber",
                        g_variant_new_uint64(container_.device)); // it holds the project's file
    fake_->set_property(cleartext.value(), "Block", "IdUUID", g_variant_new_uint32(0));
    const vermilion::Status checked =
        vermilion::check_container_with_udisks(container_, *client_, ::getuid());
    ASSERT_FALSE(checked);
    EXPECT_EQ(checked.error().message,
              std::string("Refused the guard's call ContainerOpened: ") +
                  "udisks could not be asked: " + vermilion::kUdisksAnswerReason);
}

// Another of the person's containers that is locked between two of the check's reads (one project
// closed while another opens) refuses nothing (R3-12).
TEST_F(LockTest, AContainerLockedWhileTheCheckLooksRefusesNoOther) {
    const std::string other = fake_->add_loop(fake_udisks::bytes_of(at("1a2b3c4d.madder")));
    for (const char* read : {"IdUUID", "DeviceNumber"}) {
        const auto cleartext = client_->unlock(other, fake_udisks::kPassphrase);
        ASSERT_TRUE(cleartext.is_ok());
        const std::string gone = cleartext.value();
        bool read_then = false;
        fake_->before_next_read(gone, read, [&] {
            read_then = true;
            fake_->lose(gone);
        });
        const vermilion::Status checked =
            vermilion::check_container_with_udisks(container_, *client_, ::getuid());
        EXPECT_TRUE(checked) << checked.error().message;
        EXPECT_TRUE(read_then) << read;
        EXPECT_FALSE(fake_->has(gone));
    }
}

// A container one disk image deeper inside an open project (on an image kept in it, attached and
// mounted) is refused too (S3c-5): the test's folder is shown as the image's mount.
TEST_F(LockTest, AContainerOnAnImageKeptInAnOpenProjectIsRefused) {
    for (const char* folder : {"sys/dev/block/7:9/loop", "sys/dev/block/252:100/dm",
                               "sys/dev/block/252:100/slaves/loop8", "sys/block/loop8/loop"}) {
        make_folder(folder);
    }
    make_file("sys/dev/block/7:9/loop/backing_file", "/media/ada/1a2b3c4d/inner.img\n");
    make_file("sys/dev/block/252:100/dev", "252:100\n");
    make_file("sys/dev/block/252:100/dm/uuid",
              "CRYPT-LUKS2-1a2b3c4d5b2d4e8f9a6c1d2e3f405162-luks-x\n");
    make_file("sys/block/loop8/loop/backing_file", "/home/ada/1a2b3c4d.madder\n");
    make_file("mountinfo", "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n"
                           "60 29 252:100 / /media/ada/1a2b3c4d rw - ext4 /dev/dm-0 rw\n"
                           "61 29 7:9 / " +
                               root_ + " rw - ext4 /dev/loop9 rw\n");
    // By its own name, and by a link to it from a folder outside (R4-9).
    g_autofree char* outside = g_dir_make_tmp("vermilion-guard-XXXXXX", nullptr);
    ASSERT_NE(outside, nullptr);
    vermilion::GuardContainer linked = container_;
    linked.file = std::string(outside) + "/0f3a7c1e.madder";
    const bool made = ::symlink(container_.file.c_str(), linked.file.c_str()) == 0;
    for (const auto& container : {container_, linked}) {
        const vermilion::Status checked = vermilion::check_container_with_udisks(
            container, *client_, ::getuid(), {at("sys"), at("mountinfo")});
        EXPECT_EQ(checked ? "taken" : checked.error().message,
                  "Refused the guard's call ContainerOpened: its file is inside another open "
                  "encrypted project");
    }
    ::unlink(linked.file.c_str());
    ::rmdir(outside);
    EXPECT_TRUE(made);
}

} // namespace
} // namespace guard_test
