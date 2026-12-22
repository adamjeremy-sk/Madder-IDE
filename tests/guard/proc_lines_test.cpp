// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the /proc lines the drive's users are found by: a stat line's comm and start time, and
// a maps line's device.

#include <gtest/gtest.h>
#include <sys/sysmacros.h>

#include <optional>
#include <string>

#include "apps/vermilion-guard/drive_users.h"

namespace {

using vermilion::maps_line_device;
using vermilion::parse_proc_stat;

// A stat line of the kernel's form with `comm` and the start time `start` (field 22).
std::string stat_line(const std::string& comm, const std::string& start) {
    return "4242 (" + comm + ") S 1 4242 4242 0 -1 4194560 120 0 0 0 0 0 0 0 20 0 1 0 " + start +
           " 8192 100 18446744073709551615\n";
}

TEST(ProcStatLine, ReadsTheCommAndTheStartTime) {
    struct Case {
        const char* name;
        std::string line;
        std::optional<std::string> comm; // none: the line is refused
        std::uint64_t start;
    };
    const Case cases[] = {
        {"plain", stat_line("bash", "98765"), "bash", 98765},
        {"spaces and parentheses", stat_line("a (b) c", "7"), "a (b) c", 7},
        {"fields inside the comm", stat_line("x) S 1 2 3", "55"), "x) S 1 2 3", 55},
        {"an empty comm", stat_line("", "1"), "", 1},
        {"the largest start time", stat_line("big", "18446744073709551615"), "big",
         18446744073709551615u},
        {"no closing parenthesis", "4242 (bash S 1 2 3", std::nullopt, 0},
        {"no opening parenthesis", "4242 bash) S 1 2 3", std::nullopt, 0},
        {"no space after the comm", "4242 (bash)S 1 4242 4242 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 9 0",
         std::nullopt, 0},
        {"too few fields", "4242 (bash) S 1 4242 4242 0", std::nullopt, 0},
        {"two spaces", "4242 (bash) S  1 4242 4242 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 9 0",
         std::nullopt, 0},
        {"a start time that is not a number", stat_line("bash", "12a"), std::nullopt, 0},
        {"a negative start time", stat_line("bash", "-12"), std::nullopt, 0},
        {"a start time past 64 bits", stat_line("bash", "18446744073709551616"), std::nullopt, 0},
        {"empty", "", std::nullopt, 0},
    };
    for (const Case& one : cases) {
        SCOPED_TRACE(one.name);
        const std::optional<vermilion::ProcStat> got = parse_proc_stat(one.line);
        ASSERT_EQ(got.has_value(), one.comm.has_value());
        if (got) {
            EXPECT_EQ(got->comm, *one.comm);
            EXPECT_EQ(got->start_time, one.start);
        }
    }
}

TEST(MapsLine, ReadsTheDevice) {
    struct Case {
        const char* name;
        const char* line;
        std::optional<dev_t> device; // none: the line is refused
    };
    const Case cases[] = {
        {"a program", "55d0c0a00000-55d0c0a01000 r-xp 00000000 fd:01 1310722    /usr/bin/cat",
         makedev(0xfd, 0x01)},
        {"a large minor, a path with spaces, deleted",
         "7f00-7f01 rw-p 00001000 103:1a5 99   /home/a b/file (deleted)", makedev(0x103, 0x1a5)},
        {"no file (inode 0)", "7ffd0000-7ffe0000 rw-p 00000000 00:00 0      [stack]", std::nullopt},
        {"an anonymous map", "7f00-7f01 rw-p 00000000 00:00 0", std::nullopt},
        {"inode 0 on a device", "7f00-7f01 rw-p 00000000 fd:01 0 /x", std::nullopt},
        {"no inode", "7f00-7f01 r--p 00000000 08:11", std::nullopt},
        {"an inode not a number", "7f00-7f01 r--p 00000000 08:11 x1 /x", std::nullopt},
        {"the last field", "7f00-7f01 r--p 00000000 08:11 7", makedev(8, 0x11)},
        {"no device", "7f00-7f01 r--p 00000000", std::nullopt},
        {"not hex", "7f00-7f01 r--p 00000000 zz:01 5 /x", std::nullopt},
        {"no colon", "7f00-7f01 r--p 00000000 fd01 5 /x", std::nullopt},
        {"an empty minor", "7f00-7f01 r--p 00000000 fd: 5 /x", std::nullopt},
        {"a sign", "7f00-7f01 r--p 00000000 -1:01 5 /x", std::nullopt},
        {"empty", "", std::nullopt},
    };
    for (const Case& one : cases) {
        SCOPED_TRACE(one.name);
        EXPECT_EQ(maps_line_device(one.line), one.device);
    }
}

} // namespace
