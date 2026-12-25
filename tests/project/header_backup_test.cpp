// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the header backup's file rules: its names, the area read and written whole, a backup
// read only when it is exactly what Vermilion writes, and written only through its part file.

#include "project/header_backup.h"

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "project_test_util.h"

namespace {

using vermilion::kHeaderAreaBytes;

const std::string kName = "a1b2c3d4.madder";
const std::string kBackup = ".a1b2c3d4.madder.header";
const std::string kPart = ".a1b2c3d4.madder.header.part";

// An area whose every MiB differs from the others: `seed` + its number.
std::string area_of(char seed) {
    std::string area(kHeaderAreaBytes, '\0');
    for (std::uint64_t at = 0; at < kHeaderAreaBytes; ++at) {
        area[at] = static_cast<char>(seed + static_cast<char>(at >> 20));
    }
    return area;
}

class HeaderBackupTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        folder_ = ::open(root_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        ASSERT_GE(folder_, 0);
    }
    void TearDown() override {
        ::close(folder_);
        FolderTest::TearDown();
    }
    std::optional<std::string> read(uid_t owner = ::getuid()) const {
        return vermilion::read_header_backup(folder_, kName, owner);
    }
    // Writes `area` as `name` with the mode `mode`, as a person or a program might.
    void plant(const std::string& name, const std::string& area, mode_t mode = 0600) const {
        make_file(name, area);
        ASSERT_EQ(::chmod(at(name).c_str(), mode), 0);
    }

    int folder_ = -1;
};

TEST(HeaderBackupName, IsHiddenBesideTheContainer) {
    EXPECT_EQ(vermilion::header_backup_name(kName), kBackup);
    EXPECT_EQ(vermilion::header_backup_part_name(kName), kPart);
    EXPECT_EQ(kHeaderAreaBytes, 16777216u);
}

TEST_F(HeaderBackupTest, IsWrittenThroughItsPartFileAndReadBack) {
    const mode_t before = ::umask(0277); // would leave 0400 without the fchmod()
    const vermilion::Status written = vermilion::write_header_backup(folder_, kName, area_of('a'));
    ::umask(before);
    ASSERT_TRUE(written) << written.error().message;
    EXPECT_EQ(names_in(""), std::vector<std::string>{kBackup});
    EXPECT_EQ(mode_of(kBackup), 0600u);
    const std::optional<std::string> back = read();
    ASSERT_TRUE(back.has_value());
    EXPECT_TRUE(*back == area_of('a'));
    // A new one takes the old one's place.
    ASSERT_TRUE(vermilion::write_header_backup(folder_, kName, area_of('b')));
    EXPECT_TRUE(read() == area_of('b'));
    EXPECT_EQ(names_in(""), std::vector<std::string>{kBackup});
}

TEST_F(HeaderBackupTest, OnlyAFileAsVermilionWritesItIsABackup) {
    const std::string good = area_of('a');
    plant("elsewhere", good);
    make_link(kBackup, "elsewhere");
    EXPECT_FALSE(read()) << "a link";
    std::filesystem::remove(at(kBackup));
    plant(kBackup, good);
    ASSERT_TRUE(read()) << "the file as Vermilion writes it";
    EXPECT_FALSE(read(::getuid() + 1)) << "another user's";
    for (const mode_t mode : {0644, 0640, 0400, 0700, 04600}) {
        ASSERT_EQ(::chmod(at(kBackup).c_str(), mode), 0);
        EXPECT_FALSE(read()) << std::oct << mode;
    }
    for (const std::uint64_t size :
         {kHeaderAreaBytes - 4096, kHeaderAreaBytes + 1, std::uint64_t{0}}) {
        plant(kBackup, good.substr(0, std::min(size, kHeaderAreaBytes)));
        std::filesystem::resize_file(at(kBackup), size);
        EXPECT_FALSE(read()) << size;
    }
    std::filesystem::remove(at(kBackup));
    ASSERT_EQ(::mkfifo(at(kBackup).c_str(), 0600), 0);
    EXPECT_FALSE(read()) << "a FIFO, never opened (an open would wait for a writer)";
    std::filesystem::remove(at(kBackup));
    make_folder(kBackup);
    EXPECT_FALSE(read()) << "a folder";
    std::filesystem::remove(at(kBackup));
    EXPECT_FALSE(read()) << "nothing";
}

TEST_F(HeaderBackupTest, APartFileLeftByACrashIsRemovedFirst) {
    plant(kPart, "half a backup", 0644);
    ASSERT_TRUE(vermilion::write_header_backup(folder_, kName, area_of('a')));
    EXPECT_EQ(names_in(""), std::vector<std::string>{kBackup});
    // A link in the part's place goes, and what it leads to stays as it was.
    plant("victim", "kept");
    make_link(kPart, "victim");
    ASSERT_TRUE(vermilion::write_header_backup(folder_, kName, area_of('b')));
    EXPECT_EQ(text_of("victim"), "kept");
    EXPECT_FALSE(is_link(kPart));
    EXPECT_TRUE(read() == area_of('b'));
}

TEST_F(HeaderBackupTest, AWriteThatFailsLeavesTheBackupAsItWasAndNoPart) {
    ASSERT_TRUE(vermilion::write_header_backup(folder_, kName, area_of('a')));
    const vermilion::Status short_area =
        vermilion::write_header_backup(folder_, kName, area_of('b').substr(0, 4096));
    ASSERT_FALSE(short_area);
    EXPECT_EQ(short_area.error().message, "the header area is cut short");
    EXPECT_TRUE(read() == area_of('a'));
    // A folder in the backup's place: the rename fails, the part goes, the folder stays.
    std::filesystem::remove(at(kBackup));
    make_folder(kBackup);
    const vermilion::Status refused = vermilion::write_header_backup(folder_, kName, area_of('b'));
    ASSERT_FALSE(refused);
    EXPECT_EQ(refused.error().message, g_strerror(EISDIR));
    EXPECT_EQ(names_in(""), std::vector<std::string>{kBackup});
    EXPECT_TRUE(std::filesystem::is_directory(at(kBackup)));
}

// A folder that cannot be synced (here a descriptor that only names it) still gets the backup: a
// rename that a power cut takes back is put right at the next open.
TEST_F(HeaderBackupTest, AFolderThatCannotBeSyncedStillGetsItsBackup) {
    const int named = ::open(root_.c_str(), O_PATH | O_DIRECTORY | O_CLOEXEC);
    ASSERT_GE(named, 0);
    ASSERT_NE(::fsync(named), 0);
    const vermilion::Status written = vermilion::write_header_backup(named, kName, area_of('a'));
    ::close(named);
    ASSERT_TRUE(written) << written.error().message;
    EXPECT_TRUE(read() == area_of('a'));
    EXPECT_EQ(names_in(""), std::vector<std::string>{kBackup});
}

TEST_F(HeaderBackupTest, APartIsRemovedUnlessCommittedOrLeft) {
    {
        auto part = vermilion::HeaderBackupPart::make(folder_, kName, area_of('a'));
        ASSERT_TRUE(part) << part.error().message;
        EXPECT_EQ(mode_of(kPart), 0600u);
        EXPECT_EQ(::fcntl(part.value().fd(), F_GETFL) & O_ACCMODE, O_RDWR);
        EXPECT_EQ(::fcntl(part.value().fd(), F_GETFD), FD_CLOEXEC);
        EXPECT_TRUE(vermilion::read_header_area(part.value().fd()).value() == area_of('a'));
    }
    EXPECT_TRUE(names_in("").empty());
    {
        auto part = vermilion::HeaderBackupPart::make(folder_, kName, area_of('a'));
        ASSERT_TRUE(part);
        part.value().leave();
    }
    EXPECT_EQ(names_in(""), std::vector<std::string>{kPart});
}

TEST_F(HeaderBackupTest, TheAreaIsWrittenWholeOrCutWhereTheTestSays) {
    make_file("c.madder", area_of('a') + "data after the area");
    const int fd = ::open(at("c.madder").c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_GE(fd, 0);
    ASSERT_TRUE(vermilion::write_header_area(fd, area_of('b')));
    EXPECT_TRUE(vermilion::read_header_area(fd).value() == area_of('b'));
    std::vector<std::uint64_t> told;
    const vermilion::Status cut =
        vermilion::write_header_area(fd, area_of('c'), [&told](std::uint64_t written) {
            told.push_back(written);
            return written == kHeaderAreaBytes / 2;
        });
    EXPECT_FALSE(cut);
    EXPECT_EQ(told.size(), 8u);
    const std::string left = vermilion::read_header_area(fd).value();
    EXPECT_TRUE(left == area_of('c').substr(0, kHeaderAreaBytes / 2) +
                            area_of('b').substr(kHeaderAreaBytes / 2));
    ::close(fd);
    EXPECT_EQ(text_of("c.madder").substr(kHeaderAreaBytes), "data after the area");
    const int small = ::open(at("small").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    EXPECT_EQ(vermilion::read_header_area(small).error().message, "the file is too short");
    ::close(small);
}

} // namespace
