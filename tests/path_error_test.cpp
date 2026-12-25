// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The errors about a path, and the reason taken out of one again.

#include "core/path_error.h"

#include <gtest/gtest.h>

#include <string>

namespace vermilion {
namespace {

TEST(PathErrorTest, TheMessageNamesThePathAndTheReason) {
    EXPECT_EQ(read_error("/a/b.txt", "Permission denied").message,
              "Could not read /a/b.txt: Permission denied");
    EXPECT_EQ(write_error("/a/b.txt", "No space left on device").message,
              "Could not write /a/b.txt: No space left on device");
}

TEST(PathErrorTest, TheReasonComesOutOfEither) {
    const std::string path = "/a/b.txt";
    EXPECT_EQ(path_error_reason(path, read_error(path, "gone").message), "gone");
    EXPECT_EQ(path_error_reason(path, write_error(path, "full").message), "full");
    EXPECT_EQ(path_error_reason(path, read_error(path, "").message), "");
}

TEST(PathErrorTest, AnyOtherMessageStaysWhole) {
    EXPECT_EQ(path_error_reason("/a", "Permission denied"), "Permission denied");
    EXPECT_EQ(path_error_reason("/a", read_error("/b", "gone").message), "Could not read /b: gone");
    EXPECT_EQ(path_error_reason("/a", ""), "");
}

// Names that a person or an attacker may give a file.
TEST(PathErrorTest, OddNamesChangeNothing) {
    for (const std::string path : {"/{reason}", "/{path}", "/a: b", "/a\nb", "/Could not read "}) {
        EXPECT_EQ(read_error(path, "{path}: {reason}").message,
                  "Could not read " + path + ": {path}: {reason}");
        EXPECT_EQ(path_error_reason(path, read_error(path, "x: y").message), "x: y") << path;
    }
}

} // namespace
} // namespace vermilion
