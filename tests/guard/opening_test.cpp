// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of what tells one opening of a container from every other: the kernel's number of its
// disk, and the names and the UUID that stand in for it.

#include <gtest/gtest.h>
#include <sys/sysmacros.h>

#include <string>
#include <vector>

#include "apps/vermilion-guard/opening.h"
#include "lock_fixture.h"

namespace {

using guard_test::LockTest;
using vermilion::GuardContainer;
using vermilion::is_claimed;
using vermilion::is_still_open;

class OpeningTest : public LockTest {
protected:
    // Whether `container` is still open, the kernel giving its cleartext device `number`.
    bool open(const GuardContainer& container, std::uint64_t number) {
        const auto answer = is_still_open(*client_, container,
                                          [number](const auto&, const auto&) { return number; });
        EXPECT_TRUE(answer.is_ok());
        return answer.is_ok() && answer.value();
    }
};

TEST_F(OpeningTest, ReadsTheKernelsNumbers) {
    for (const char* folder : {"sys/dev/block/252:3", "sys/block/dm-3", "sys/block/loop0"}) {
        make_folder(folder);
    }
    make_file("sys/dev/block/252:3/diskseq", "41\n");
    make_file("sys/block/dm-3/diskseq", "41\n");
    make_file("sys/block/loop0/diskseq", "40\n");
    EXPECT_EQ(vermilion::opening_number(makedev(252, 3), at("sys")), 41u);
    EXPECT_EQ(vermilion::opening_number(makedev(252, 4), at("sys")), 0u);
    EXPECT_EQ(vermilion::newest_opening_number(at("sys")), 41u);
    EXPECT_EQ(vermilion::newest_opening_number(at("missing")), 0u);
}

// The number decides wherever both sides have it: the same names with another number are another
// opening, and a file renamed and a file system made again are the same one.
TEST_F(OpeningTest, IsKnownByItsNumber) {
    container_.opening = 7;
    EXPECT_TRUE(open(container_, 7));
    EXPECT_FALSE(open(container_, 8));
    GuardContainer other = container_;
    other.opening = 8;
    EXPECT_FALSE(is_claimed(container_, {other}));
    other.opening = 7;
    other.fs_uuid = "";
    other.file = at("moved.madder");
    other.inode += 1;
    EXPECT_TRUE(is_claimed(container_, {other}));
    EXPECT_TRUE(open(other, 7));
    other.loop = "/org/freedesktop/UDisks2/block_devices/loop7";
    EXPECT_FALSE(is_claimed(container_, {other}));
    EXPECT_FALSE(open(other, 7));
}

// Without a number on either side the file or the file system's UUID tell, one of them at least.
TEST_F(OpeningTest, IsKnownByItsFileOrFileSystemWithoutANumber) {
    GuardContainer numbered = container_;
    numbered.opening = 7;
    EXPECT_TRUE(open(numbered, 0)); // the kernel shows none now
    EXPECT_TRUE(is_claimed(numbered, {container_}));
    GuardContainer other = container_;
    other.inode += 1;
    EXPECT_TRUE(open(other, 7));
    other.fs_uuid = "1a2b3c4d-5b2d-4c8e-9a1f-3d6b8e2c4a70";
    EXPECT_FALSE(open(other, 7));
    other.inode -= 1;
    EXPECT_TRUE(open(other, 7));
}

// Locked, or udisks away: gone only when udisks says so.
TEST_F(OpeningTest, IsGoneOnlyWhenUdisksSaysSo) {
    ASSERT_TRUE(client_->unmount(container_.cleartext).is_ok());
    ASSERT_TRUE(client_->lock(container_.loop).is_ok());
    EXPECT_FALSE(open(container_, 0));
    fake_->drop_name();
    EXPECT_FALSE(is_still_open(*client_, container_).is_ok());
}

} // namespace
