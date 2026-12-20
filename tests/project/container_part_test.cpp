// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of how the container file is made: under its part name, given its own name at the end,
// with what stopped makes left behind removed (and nothing else), and written in place on btrfs.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <linux/magic.h>
#include <sys/stat.h>
#include <sys/vfs.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <string>
#include <vector>

#include "project/container_file.h"
#include "project/container_name.h"
#include "project_test_util.h"

namespace {

using Names = std::vector<std::string>;

TEST(ContainerPartName, IsHiddenAndNeverAContainersName) {
    EXPECT_EQ(vermilion::container_part_name("0f3a7c1e.pvp"), ".0f3a7c1e.pvp.part");
    EXPECT_TRUE(vermilion::is_container_part_name(".0f3a7c1e.pvp.part"));
    EXPECT_FALSE(vermilion::is_container_file_name(".0f3a7c1e.pvp.part"));
    for (const char* other :
         {"0f3a7c1e.pvp", ".0f3a7c1e.pvp", "0f3a7c1e.pvp.part", ".part", ".0F3A7C1E.pvp.part",
          ".0f3a7c1e.pvp.part.x", ".acme.pvp.part", "x/.0f3a7c1e.pvp.part"}) {
        EXPECT_FALSE(vermilion::is_container_part_name(other)) << other;
    }
}

constexpr std::uint64_t kSize = 32 * 1048576;

vermilion::Result<vermilion::FileSystemType> ext4(int) {
    return vermilion::Result<vermilion::FileSystemType>::ok({EXT4_SUPER_MAGIC, "ext4"});
}

using PartFile = project_test::FolderTest;

// Its own name at the end, never over a file that took it meanwhile.
TEST_F(PartFile, IsGivenItsOwnNameOnlyWhileTheNameIsFree) {
    auto made =
        vermilion::ContainerFile::make(root_, "0f3a7c1e.pvp", kSize, {}, nullptr, ext4, kSize);
    ASSERT_TRUE(made && made.value()) << (made ? "" : made.error().message);
    vermilion::ContainerFile& file = *made.value();
    make_file("0f3a7c1e.pvp", "taken");
    EXPECT_EQ(file.give_name("0f3a7c1e.pvp").error().message, g_strerror(EEXIST));
    EXPECT_EQ(file.path(), at(".0f3a7c1e.pvp.part"));
    std::filesystem::remove(at("0f3a7c1e.pvp"));
    ASSERT_TRUE(file.give_name("0f3a7c1e.pvp"));
    EXPECT_EQ(file.path(), at("0f3a7c1e.pvp"));
    EXPECT_EQ(names_in(""), Names{"0f3a7c1e.pvp"});
}

// On btrfs (by the stand-in) the file is made no-copy-on-write before its first byte; the test's
// own folder is not btrfs, so the flag does not hold and nothing is made.
TEST_F(PartFile, OnBtrfsIsWrittenInPlaceOrNotMadeAtAll) {
    struct statfs fs {};
    ASSERT_EQ(::statfs(root_.c_str(), &fs), 0);
    if (fs.f_type == BTRFS_SUPER_MAGIC) {
        GTEST_SKIP() << "the test's folder is on btrfs";
    }
    const vermilion::FileSystemCall btrfs = [](int) {
        return vermilion::Result<vermilion::FileSystemType>::ok({BTRFS_SUPER_MAGIC, "btrfs"});
    };
    const auto made =
        vermilion::ContainerFile::make(root_, "0f3a7c1e.pvp", kSize, {}, nullptr, btrfs, kSize);
    ASSERT_FALSE(made);
    EXPECT_EQ(made.error().message,
              "Could not make " + at("0f3a7c1e.pvp") + ": " + vermilion::kNoCowReason);
    EXPECT_TRUE(names_in("").empty());
}

class LeftoverParts : public project_test::FolderTest {
protected:
    // Sets the times of `name` (a link itself, not followed) to `seconds` ago.
    void age(const std::string& name, long seconds) const {
        const timespec then{std::time(nullptr) - seconds, 0};
        const timespec times[2] = {then, then};
        ASSERT_EQ(::utimensat(AT_FDCWD, at(name).c_str(), times, AT_SYMLINK_NOFOLLOW), 0) << name;
    }
};

TEST_F(LeftoverParts, ANewMakeRemovesOnlyOldPartFilesOfItsOwner) {
    const long old = vermilion::kPartLeftoverSeconds + 60;
    make_file(".0f3a7c1e.pvp.part", "left by a crash");
    age(".0f3a7c1e.pvp.part", old);
    make_file(".1a2b3c4d.pvp.part", "a make still running");
    age(".1a2b3c4d.pvp.part", 60);
    make_file(".2b3c4d5e.pvp.part.bak", "another name");
    make_file("3c4d5e6f.pvp", "a container");
    make_folder(".4d5e6f70.pvp.part");
    make_link(".5e6f7081.pvp.part", "3c4d5e6f.pvp");
    for (const char* name :
         {".2b3c4d5e.pvp.part.bak", "3c4d5e6f.pvp", ".4d5e6f70.pvp.part", ".5e6f7081.pvp.part"}) {
        age(name, old);
    }
    Names kept = {".1a2b3c4d.pvp.part", ".2b3c4d5e.pvp.part.bak", ".4d5e6f70.pvp.part",
                  ".5e6f7081.pvp.part", "3c4d5e6f.pvp"};
    if (::getuid() == 0) { // another user's (root alone can give a file away)
        make_file(".6f708192.pvp.part", "another user's");
        ASSERT_EQ(::chown(at(".6f708192.pvp.part").c_str(), 65534, 65534), 0);
        age(".6f708192.pvp.part", old);
        kept.insert(kept.begin() + 4, ".6f708192.pvp.part");
    }
    std::atomic<bool> cancel{true}; // the make stops before its first block, its own file removed
    const auto made =
        vermilion::ContainerFile::make(root_, "9a8b7c6d.pvp", kSize, {}, &cancel, ext4, kSize);
    ASSERT_FALSE(made);
    EXPECT_EQ(names_in(""), kept);
    EXPECT_EQ(text_of("3c4d5e6f.pvp"), "a container");
}

} // namespace
