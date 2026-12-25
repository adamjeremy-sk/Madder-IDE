// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the core version string.

#include <gtest/gtest.h>

#include <glib.h>

#include <string>

#include "core/version.h"

// VERMILION_EXPECTED_VERSION is the version the top CMakeLists.txt gives the build
// (tests/CMakeLists.txt passes it to this file alone).
TEST(CoreVersion, IsTheVersionOfTheBuild) {
    EXPECT_EQ(std::string(vermilion::version()), VERMILION_EXPECTED_VERSION);
}

TEST(CoreVersion, IsThreeNumbersAndAnOptionalPreReleaseMark) {
    EXPECT_TRUE(g_regex_match_simple("^[0-9]+\\.[0-9]+\\.[0-9]+(~[a-z]+[0-9]*)?$",
                                     vermilion::version(), G_REGEX_DEFAULT, G_REGEX_MATCH_DEFAULT))
        << vermilion::version();
}

TEST(CoreVersion, TheVersionLineNamesTheProgramAndTheVersion) {
    EXPECT_EQ(vermilion::version_line("Vermilion Editor"),
              std::string("Vermilion Editor ") + VERMILION_EXPECTED_VERSION);
    EXPECT_EQ(vermilion::version_line("Another Editor"),
              std::string("Another Editor ") + VERMILION_EXPECTED_VERSION);
}
