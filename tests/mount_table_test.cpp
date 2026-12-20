// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for mount_table: the lines of /proc/self/mountinfo that Ubuntu 24.04, 26.04 and 26.10 gave
// for a container that udisks mounted, the kernel's escapes, the mount on top, the options, and
// the lines that spoil the table.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <string>
#include <utility>
#include <vector>

#include "core/mount_table.h"

namespace {

using vermilion::has_mount_options;
using vermilion::mount_at;
using vermilion::MountEntry;
using vermilion::parse_mount_table;
using Options = std::vector<std::string>;

// Lines of the lab's 24.04 VM, around which each test puts its own.
const std::string kOthers =
    "22 29 0:21 / /sys rw,nosuid,nodev,noexec,relatime shared:7 - sysfs sysfs rw\n"
    "29 1 252:1 / / rw,relatime shared:1 - ext4 /dev/vda rw\n"
    "26 22 0:6 / /sys/kernel/security rw,nosuid,nodev,noexec,relatime shared:8 - securityfs "
    "securityfs rw\n";

// The one entry of `text` (with kOthers around it) at `mount_point`; a failure when there is none.
MountEntry entry_at(const std::string& text, const std::string& mount_point) {
    const auto table = parse_mount_table(kOthers + text + "\n" + kOthers);
    EXPECT_TRUE(table.is_ok()) << text;
    const auto entry = table.is_ok() ? mount_at(table.value(), mount_point) : std::nullopt;
    EXPECT_TRUE(entry.has_value()) << text;
    return entry.value_or(MountEntry{});
}

// The lines the lab's three releases gave (FINDINGS 6, logs <REL>_q4567.log).
TEST(MountTable, ReadsTheLinesOfEachRelease) {
    const std::vector<std::pair<std::string, std::string>> lines = {
        {"54 29 252:0 / /media/tester/abcd1234 rw,nosuid,nodev,relatime shared:137 - ext4 "
         "/dev/mapper/luks-831953ed-4f17-4179-bb59-24631fd310c3 rw,errors=remount-ro",
         "/media/tester/abcd1234"},
        {"67 31 252:0 / /run/media/tester/abcd1234 rw,nosuid,nodev,relatime shared:142 - ext4 "
         "/dev/mapper/luks-0ae9c8d7-a7e1-4a91-a674-3a64aee6bdbf rw,errors=remount-ro",
         "/run/media/tester/abcd1234"},
        {"69 33 252:0 / /run/media/tester/abcd1234 rw,nosuid,nodev,relatime shared:142 - ext4 "
         "/dev/mapper/luks-53d433fb-09e5-480a-ba62-13f0afb7f550 rw,errors=remount-ro",
         "/run/media/tester/abcd1234"},
    };
    for (const auto& [line, mount_point] : lines) {
        const MountEntry entry = entry_at(line, mount_point);
        EXPECT_EQ(entry.dev_major, 252u);
        EXPECT_EQ(entry.dev_minor, 0u);
        EXPECT_EQ(entry.root, "/");
        EXPECT_EQ(entry.mount_point, mount_point);
        EXPECT_EQ(entry.options, (Options{"rw", "nosuid", "nodev", "relatime"}));
        EXPECT_EQ(entry.fstype, "ext4");
        EXPECT_EQ(entry.super_options, (Options{"rw", "errors=remount-ro"}));
    }
}

TEST(MountTable, ReadsTheKernelsEscapes) {
    const MountEntry entry =
        entry_at("70 29 7:12 /a\\134b /media/tester/my\\040disk\\011\\012x rw,nosuid - "
                 "fuse.my\\040fs src\\040x rw,user_id=1000,note=a\\054b",
                 "/media/tester/my disk\t\nx");
    EXPECT_EQ(entry.dev_major, 7u);
    EXPECT_EQ(entry.dev_minor, 12u);
    EXPECT_EQ(entry.root, "/a\\b");
    EXPECT_EQ(entry.fstype, "fuse.my fs");
    EXPECT_EQ(entry.super_options, (Options{"rw", "user_id=1000", "note=a,b"}));
}

TEST(MountTable, OptionalFieldsMayBeNoneOrManyAndTheSourceEmpty) {
    for (const std::string line : {"54 29 252:0 / /m rw,nosuid - ext4 /dev/x rw",
                                   "54 29 252:0 / /m rw,nosuid shared:1 master:2 propagate_from:3 "
                                   "unbindable - ext4 /dev/x rw",
                                   "54 29 252:0 / /m rw,nosuid shared:1 - ext4  rw"}) {
        const MountEntry entry = entry_at(line, "/m");
        EXPECT_EQ(entry.options, (Options{"rw", "nosuid"})) << line;
        EXPECT_EQ(entry.fstype, "ext4") << line;
        EXPECT_EQ(entry.super_options, Options{"rw"}) << line;
    }
    EXPECT_EQ(parse_mount_table("").value().size(), 0u);
}

// A mount on top hides the one below it (a FUSE mount put on the container's folder).
TEST(MountTable, TheMountOnTopCounts) {
    const auto table =
        parse_mount_table("54 29 252:0 / /media/t/abcd1234 rw,nosuid,nodev - ext4 /dev/dm-0 rw\n"
                          "80 54 0:60 / /media/t/abcd1234 rw,nosuid,nodev - fuse.sshfs x rw\n");
    ASSERT_TRUE(table.is_ok());
    EXPECT_EQ(mount_at(table.value(), "/media/t/abcd1234").value().fstype, "fuse.sshfs");
    EXPECT_EQ(mount_at(table.value(), "/media/t/abcd"), std::nullopt);
    EXPECT_EQ(mount_at(table.value(), "/media/t/abcd1234/"), std::nullopt);
}

TEST(MountTable, OnlyTheMountsOwnOptionsCount) {
    MountEntry entry;
    entry.options = {"rw", "nosuid", "nodev", "relatime"};
    entry.super_options = {"rw", "errors=remount-ro"};
    EXPECT_TRUE(has_mount_options(entry, {}));
    EXPECT_TRUE(has_mount_options(entry, {"nodev", "nosuid"}));
    EXPECT_FALSE(has_mount_options(entry, {"nosuid", "nodev", "noexec"}));
    EXPECT_FALSE(has_mount_options(entry, {"errors=remount-ro"}));
}

// Btrfs gives each subvolume a device number of its own, so st_dev never matches the table's
// MAJ:MIN there: a file's mount is found by its mount ID (statx()), which the table has first.
TEST(MountTable, AMountIsFoundByItsId) {
    const auto table =
        parse_mount_table(kOthers + "60 29 0:44 / /b rw,relatime - btrfs /dev/loop0 rw,subvol=/\n" +
                          "61 29 0:44 /sub /s rw,relatime - btrfs /dev/loop0 rw,subvol=/sub\n");
    ASSERT_TRUE(table.is_ok());
    const auto top = vermilion::mount_with_id(table.value(), 61);
    ASSERT_TRUE(top.has_value());
    EXPECT_EQ(top->mount_id, 61u);
    EXPECT_EQ(top->mount_point, "/s");
    EXPECT_EQ(top->fstype, "btrfs");
    EXPECT_EQ(vermilion::mount_with_id(table.value(), 29)->mount_point, "/");
    EXPECT_FALSE(vermilion::mount_with_id(table.value(), 62));
}

// The kernel's own type of the mount an open file lies on: /proc is "proc" whatever statfs says.
TEST(MountTable, TheTypeOfTheMountAFileLiesOn) {
    const int fd = ::open("/proc/self/status", O_RDONLY | O_CLOEXEC);
    ASSERT_GE(fd, 0);
    const auto type = vermilion::mount_type_of(fd);
    ::close(fd);
    ASSERT_TRUE(type.is_ok()) << type.error().message;
    EXPECT_EQ(type.value(), "proc");
    EXPECT_FALSE(vermilion::mount_type_of(-1).is_ok());
}

TEST(MountTable, ALineNotInTheKernelsFormSpoilsTheWholeTable) {
    for (const std::string line : {
             "54 29 252:0 / /m rw - ext4 /dev/x",             // two fields after the dash
             "54 29 252:0 / /m rw - ext4 /dev/x rw more",     // four
             "54 29 252:0 / /m rw shared:1 ext4 /dev/x rw",   // no dash
             "54 29 252:0 / /m - ext4 /dev/x rw",             // a dash as field 6
             "54 29  252:0 / /m rw - ext4 /dev/x rw",         // two spaces
             "54 29 252 / /m rw - ext4 /dev/x rw",            // a device without its minor
             "54 29 252:0:1 / /m rw - ext4 /dev/x rw",        // three numbers
             "54 29 +252:0 / /m rw - ext4 /dev/x rw",         // a sign
             "54 29 252:4294967296 / /m rw - ext4 /dev/x rw", // too large
             "54 29 252:0 / /m\\04 rw - ext4 /dev/x rw",      // an escape cut short
             "54 29 252:0 / /m\\400 rw - ext4 /dev/x rw",     // above \377
             "54 29 252:0 / /m\\x20a rw - ext4 /dev/x rw",    // not octal
             "54 29 252:0 / /m\\0a0 rw - ext4 /dev/x rw",     // its second digit not octal
             "54 29 252:0 / /m rw - ext4 /dev/x rw,a=\\",     // a backslash at the end
             "54 29 252:0 / /m rw - ext\\0094 /dev/x rw",     // 9 is not octal
             "x4 29 252:0 / /m rw - ext4 /dev/x rw",          // a mount ID that is no number
         }) {
        const auto table = parse_mount_table(kOthers + line + "\n" + kOthers);
        ASSERT_FALSE(table.is_ok()) << line;
        EXPECT_EQ(table.error().message, vermilion::kMountTableReason) << line;
    }
}

} // namespace
