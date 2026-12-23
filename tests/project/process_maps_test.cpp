// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the memory maps' lines read strictly, and an address placed in its file, on text in
// the kernel's form.

#include <gtest/gtest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "project/process_maps.h"

namespace {

using vermilion::MapsEntry;

// A program mapped at 0x5600..., a library whose path holds spaces, a deleted one, one file mapped
// twice, anonymous maps (one with the trailing space the kernel writes) and named ones.
const char kMaps[] =
    "560000000000-560000002000 r--p 00000000 fe:00 59                         /usr/bin/ide\n"
    "560000002000-560000007000 r-xp 00002000 fe:00 59                         /usr/bin/ide\n"
    "560000007000-560000009000 r--p 00007000 fe:00 59                         /usr/bin/ide\n"
    "560000100000-560000200000 rw-p 00000000 00:00 0                          [heap]\n"
    "7f0000000000-7f0000001000 r--p 00000000 103:02 1234                      /opt/my app/lib "
    "x.so\n"
    "7f0000001000-7f0000004000 r-xp 00001000 103:02 1234                      /opt/my app/lib "
    "x.so\n"
    "7f0000010000-7f0000011000 r--p 00000000 fe:00 77   /tmp/old lib.so (deleted)\n"
    "7f0000011000-7f0000013000 r-xp 00001000 fe:00 77   /tmp/old lib.so (deleted)\n"
    "7f0000020000-7f0000021000 rw-p 00000000 00:00 0 \n"
    "7f0000030000-7f0000031000 r--p 00000000 fe:00 88                         /lib/twice.so\n"
    "7f0000031000-7f0000032000 r-xp 00001000 fe:00 88                         /lib/twice.so\n"
    "7f0000040000-7f0000041000 r--p 00000000 fe:00 88                         /lib/twice.so\n"
    "7f0000041000-7f0000042000 r-xp 00001000 fe:00 88                         /lib/twice.so\n"
    "7f0000050000-7f0000051000 r-xp 00003000 fe:00 99                         /lib/nobase.so\n"
    "7ffc00000000-7ffc00002000 r-xp 00000000 00:00 0                          [vdso]\n"
    "7ffc00010000-7ffc00011000 rw-p 00000000 00:00 0";

std::vector<MapsEntry> parsed() {
    const auto maps = vermilion::parse_process_maps(kMaps);
    EXPECT_TRUE(maps) << maps.error().message;
    return maps ? maps.value() : std::vector<MapsEntry>{};
}

TEST(ProcessMaps, ReadsEachField) {
    const std::vector<MapsEntry> maps = parsed();
    ASSERT_EQ(maps.size(), 16u);
    const MapsEntry& text = maps[1];
    EXPECT_EQ(text.start, 0x560000002000u);
    EXPECT_EQ(text.end, 0x560000007000u);
    EXPECT_EQ(text.perms, "r-xp");
    EXPECT_EQ(text.offset, 0x2000u);
    EXPECT_EQ(text.dev_major, 0xfeu);
    EXPECT_EQ(text.dev_minor, 0u);
    EXPECT_EQ(text.inode, 59u);
    EXPECT_EQ(text.path, "/usr/bin/ide");
    EXPECT_FALSE(text.deleted);
    EXPECT_EQ(maps[4].dev_major, 0x103u);
    EXPECT_EQ(maps[4].path, "/opt/my app/lib x.so");
    EXPECT_EQ(maps[3].path, "[heap]");
}

TEST(ProcessMaps, KeepsSpacesAndMarksADeletedFile) {
    const std::vector<MapsEntry> maps = parsed();
    ASSERT_EQ(maps.size(), 16u);
    EXPECT_EQ(maps[6].path, "/tmp/old lib.so");
    EXPECT_TRUE(maps[6].deleted);
    EXPECT_EQ(maps[8].path, "");
    EXPECT_EQ(maps[8].inode, 0u);
    EXPECT_EQ(maps[15].path, "");
}

TEST(ProcessMaps, ReadsNothingFromNothing) {
    const auto maps = vermilion::parse_process_maps("");
    ASSERT_TRUE(maps);
    EXPECT_TRUE(maps.value().empty());
}

TEST(ProcessMaps, RefusesALineOutOfForm) {
    const std::string good = "1000-2000 r-xp 00000000 fe:00 59 /a\n";
    for (const char* bad : {
             "",                                 // an empty line
             "1000 2000 r-xp 00000000 fe:00 59", // no dash
             "1000-2000 r-x 00000000 fe:00 59",  // three letters of permissions
             "1000-2000 rwxq 00000000 fe:00 59", // neither private nor shared
             "1000-2000 r-xp 0000000g fe:00 59", // not hex
             "1000-2000 r-xp 00000000 FE:00 59", // upper-case hex
             "1000-2000 r-xp 00000000 fe00 59",  // no colon in the device
             "1000-2000 r-xp 00000000 fe:00 5a", // the inode is decimal
             "1000-2000 r-xp 00000000 fe:00",    // no inode
             "2000-1000 r-xp 00000000 fe:00 59", // the end before the start
             "1000-1000 r-xp 00000000 fe:00 59", // an empty range
             "11112222333344445-ffffffffffffffff r-xp 00000000 fe:00 59", // 17 digits
             "1000-2000  r-xp 00000000 fe:00 59",                         // two spaces
         }) {
        const auto maps = vermilion::parse_process_maps(good + bad + "\n" + good);
        ASSERT_FALSE(maps) << bad;
        EXPECT_EQ(maps.error().message,
                  "Could not read the memory maps: line 2 is not in the kernel's form")
            << bad;
    }
}

TEST(ProcessMaps, LocatesAnAddressFromItsFilesLoadBase) {
    const std::vector<MapsEntry> maps = parsed();
    struct Case {
        std::uint64_t address;
        const char* path;
        std::uint64_t offset;
        bool deleted;
    };
    const Case cases[] = {
        {0x560000000000, "/usr/bin/ide", 0, false},
        {0x560000003456, "/usr/bin/ide", 0x3456, false},
        {0x560000008fff, "/usr/bin/ide", 0x8fff, false},
        {0x7f0000002abc, "/opt/my app/lib x.so", 0x2abc, false},
        {0x7f0000012000, "/tmp/old lib.so", 0x2000, true},
        {0x7f0000031800, "/lib/twice.so", 0x1800, false},
        {0x7f0000041800, "/lib/twice.so", 0x1800, false},
    };
    for (const Case& c : cases) {
        const auto found = vermilion::locate(maps, c.address);
        ASSERT_TRUE(found) << std::hex << c.address;
        EXPECT_EQ(found->path, c.path) << std::hex << c.address;
        EXPECT_EQ(found->offset, c.offset) << std::hex << c.address;
        EXPECT_EQ(found->deleted, c.deleted) << std::hex << c.address;
    }
}

TEST(ProcessMaps, LocatesNothingOutsideAMappedFile) {
    const std::vector<MapsEntry> maps = parsed();
    for (const std::uint64_t address : {
             std::uint64_t{0},
             std::uint64_t{0x560000009000}, // the end of the program's last map
             std::uint64_t{0x560000100010}, // the heap
             std::uint64_t{0x7f0000020010}, // an anonymous map
             std::uint64_t{0x7f0000050010}, // a file with no map at offset 0
             std::uint64_t{0x7ffc00000100}, // the vdso
             std::uint64_t{0xffffffffffffffff},
         }) {
        EXPECT_FALSE(vermilion::locate(maps, address)) << std::hex << address;
    }
}

} // namespace
