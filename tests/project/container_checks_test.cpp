// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the open's checks on their own: the plain ext4 superblock, the write lease (taken,
// broken, released, and never a signal), the header and data read again, and the mount's place and
// options against mount table lines of the releases' form.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/xattr.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "core/mount_table.h"
#include "plain_ext4.h"
#include "project/container_checks.h"
#include "project_test_util.h"

namespace {

using project_test::plain_ext4_superblock;
using project_test::put_le;
using vermilion::check_mount;
using vermilion::FileLease;
using vermilion::kSuperblockBytes;
using vermilion::looks_like_plain_ext4;

TEST(ContainerChecks, APlainExt4SuperblockIsToldFromEncryptedBytes) {
    struct Case {
        std::size_t at, size;
        std::uint32_t value;
        bool plain;
    };
    const std::vector<Case> cases = {
        {0, 0, 0, true},   {24, 4, 6, true},  {76, 4, 0, true},  {56, 2, 0xEF52, false},
        {24, 4, 7, false}, {76, 4, 2, false}, {40, 4, 0, false}, {32, 4, 0, false},
    };
    for (const Case& c : cases) {
        std::string bytes = plain_ext4_superblock();
        put_le(bytes, c.at, c.value, c.size);
        EXPECT_EQ(looks_like_plain_ext4(bytes), c.plain) << c.at << " = " << c.value;
    }
    EXPECT_FALSE(looks_like_plain_ext4(plain_ext4_superblock().substr(0, kSuperblockBytes - 1)));
    EXPECT_FALSE(looks_like_plain_ext4(std::string(kSuperblockBytes, '\0')));
}

class ContainerFileChecks : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        make_file("c.madder", "");
        std::filesystem::resize_file(at("c.madder"),
                                     vermilion::kSuperblockOffset + kSuperblockBytes);
        fd_ = ::open(at("c.madder").c_str(), O_RDWR | O_CLOEXEC);
        ASSERT_GE(fd_, 0);
    }
    void TearDown() override {
        ::close(fd_);
        FolderTest::TearDown();
    }
    int fd_ = -1;
};

TEST_F(ContainerFileChecks, TheLeaseIsRefusedBrokenAndReleasedWithoutASignal) {
    const int other = ::open(at("c.madder").c_str(), O_RDONLY | O_CLOEXEC);
    const auto refused = FileLease::take(fd_);
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().message, vermilion::kOtherProgramReason);
    ::close(other);
    {
        auto lease = FileLease::take(fd_);
        ASSERT_TRUE(lease && lease.value().held());
        EXPECT_FALSE(lease.value().broken());
        // Another open waits for the lease (here: refused at once) and breaks it. SIGIO's default
        // would end this program, had the lease left this process the file's owner.
        EXPECT_EQ(::open(at("c.madder").c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC), -1);
        EXPECT_EQ(errno, EWOULDBLOCK);
        EXPECT_TRUE(lease.value().broken());
        EXPECT_EQ(::fcntl(fd_, F_GETOWN), 0);
    }
    EXPECT_EQ(::fcntl(fd_, F_GETLEASE), F_UNLCK);
    const int after = ::open(at("c.madder").c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    EXPECT_GE(after, 0);
    ::close(after);
    // Where there is no lease (here: a folder), the open stops: it would not see another program.
    make_folder("folder");
    const int folder = ::open(at("folder").c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    const auto none = FileLease::take(folder);
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().message, vermilion::kNoLeaseReason);
    ::close(folder);
}

TEST_F(ContainerFileChecks, BeforeTheLeaseTheFileIsMadeItsOwnersAlone) {
    // An access ACL that lets "nobody" write, as setfacl -m u:nobody:rw writes it: version 2, then
    // (tag, permissions, id) for the owner, a user, the group, the mask and the others.
    std::string acl(44, '\0');
    put_le(acl, 0, 2, 4);
    std::size_t at = 4;
    for (const std::uint32_t entry : {0x01u, 0x02u, 0x04u, 0x10u, 0x20u}) {
        put_le(acl, at, entry, 2);
        put_le(acl, at + 2, 6, 2);
        put_le(acl, at + 4, entry == 0x02u ? 65534u : 0xffffffffu, 4);
        at += 8;
    }
    ASSERT_EQ(::fchmod(fd_, 0666), 0);
    const bool has_acls =
        ::fsetxattr(fd_, "system.posix_acl_access", acl.data(), acl.size(), 0) == 0;
    ASSERT_TRUE(FileLease::take(fd_));
    struct stat st {};
    ASSERT_EQ(::fstat(fd_, &st), 0);
    EXPECT_EQ(st.st_mode & 07777, 0600u);
    EXPECT_EQ(::fgetxattr(fd_, "system.posix_acl_access", nullptr, 0), -1);
    EXPECT_EQ(errno, has_acls ? ENODATA : EOPNOTSUPP);
    // Without an ACL, the same.
    ASSERT_EQ(::fchmod(fd_, 0644), 0);
    ASSERT_TRUE(FileLease::take(fd_));
    ASSERT_EQ(::fstat(fd_, &st), 0);
    EXPECT_EQ(st.st_mode & 07777, 0600u);
}

TEST_F(ContainerFileChecks, TheHeaderAndTheDataStartAreReadAgain) {
    const std::string header(vermilion::kLuksHeaderBytes, '\x42');
    ASSERT_EQ(::pwrite(fd_, header.data(), header.size(), 0), static_cast<ssize_t>(header.size()));
    const auto read = vermilion::read_header_bytes(fd_);
    ASSERT_TRUE(read);
    EXPECT_EQ(read.value(), header);
    EXPECT_TRUE(vermilion::check_unchanged(fd_, header));
    ASSERT_EQ(::pwrite(fd_, "\x43", 1, 20000), 1);
    EXPECT_EQ(vermilion::check_unchanged(fd_, header).error().message,
              vermilion::kHeaderChangedReason);
    ASSERT_EQ(::pwrite(fd_, "\x42", 1, 20000), 1);
    const std::string plain = plain_ext4_superblock();
    ASSERT_EQ(::pwrite(fd_, plain.data(), plain.size(), 16777216 + 1024),
              static_cast<ssize_t>(plain.size()));
    EXPECT_EQ(vermilion::check_unchanged(fd_, header).error().message, vermilion::kPlainDataReason);
    ASSERT_EQ(::ftruncate(fd_, 1000), 0);
    EXPECT_FALSE(vermilion::read_header_bytes(fd_));
}

class MountCheck : public project_test::FolderTest {
protected:
    // A mount table line of `device` at `point`, as 24.04, 26.04 and 26.10 write them.
    static std::string line(const std::string& point, const std::string& device = "252:0",
                            const std::string& options = "rw,nosuid,nodev,relatime",
                            const std::string& type = "ext4",
                            const std::string& super = "rw,errors=remount-ro",
                            const std::string& root = "/") {
        return "54 29 " + device + " " + root + " " + point + " " + options + " shared:137 - " +
               type + " /dev/mapper/luks-0f3a7c1e " + super + "\n";
    }
    vermilion::Status check(const std::string& point, const std::string& table) {
        return check_mount(point, "0f3a7c1e", makedev(252, 0), {{at("media"), at("run")}, "tester"},
                           table);
    }
    const std::string home_ = "26 1 253:1 / / rw,relatime shared:1 - ext4 /dev/vda rw\n";
};

TEST_F(MountCheck, OnlyItsOwnPlaceDeviceAndOptionsPass) {
    const std::string media = at("media/tester/0f3a7c1e");
    const std::string run = at("run/tester/0f3a7c1e");
    EXPECT_TRUE(check(media, home_ + line(media)));
    EXPECT_TRUE(check(run, home_ + line(run)));
    struct Case {
        std::string point, table, reason;
    };
    const std::string options = vermilion::kMountReason;
    const std::vector<Case> cases = {
        {at("media/tester/f00d1234"), line(at("media/tester/f00d1234")), "it was mounted at"},
        {at("media/tester/0f3a7c1e1"), line(at("media/tester/0f3a7c1e1")), "it was mounted at"},
        {media, home_, options},
        {media, line(media, "252:1"), options},
        {media, line(media, "252:0", "rw,nosuid,nodev,relatime", "ext4", "rw", "/sub"), options},
        {media, line(media) + line(media, "7:3"), options},
        {media, line(media, "252:0", "rw,nosuid,relatime"), options},
        {media, line(media, "252:0", "rw,nodev,relatime"), options},
        {media, line(media, "252:0", "ro,nosuid,nodev,relatime"), options},
        {media, line(media, "252:0", "rw,nosuid,nodev", "ext4", "ro,errors=remount-ro"), options},
        {media, line(media, "252:0", "rw,relatime", "ext4", "rw,nosuid,nodev"), options},
        {media, line(media, "252:0", "rw,nosuid,nodev", "ext2"), vermilion::kNotExt4Reason},
        {media, line(media) + "garbage\n", vermilion::kMountTableReason},
    };
    for (const Case& c : cases) {
        const vermilion::Status status = check(c.point, c.table);
        ASSERT_FALSE(status) << c.point << " " << c.table;
        EXPECT_NE(status.error().message.find(c.reason), std::string::npos)
            << status.error().message;
    }
}

TEST_F(MountCheck, AFolderLeftInItsPlaceGivesTheCommandThatRemovesIt) {
    const std::string left = at("media/tester/0f3a7c1e");
    const std::string point = left + "1";
    make_folder("media/tester/0f3a7c1e");
    const vermilion::Status status = check(point, home_ + line(point));
    ASSERT_FALSE(status);
    EXPECT_NE(status.error().message.find("an empty folder left by an earlier session"),
              std::string::npos);
    EXPECT_NE(status.error().message.find(": sudo rmdir " + left), std::string::npos);
    // Another drive mounted at the place is not a leftover folder.
    EXPECT_EQ(check(point, line(left, "252:7") + line(point)).error().message.find("empty folder"),
              std::string::npos);
    EXPECT_EQ(vermilion::leftover_folder_command("/media/tester/0f3a7c1e"),
              "sudo rmdir /media/tester/0f3a7c1e");
    EXPECT_EQ(vermilion::leftover_folder_command("/media/an o'neil/0f3a7c1e"),
              "sudo rmdir '/media/an o'\\''neil/0f3a7c1e'");
}

} // namespace
