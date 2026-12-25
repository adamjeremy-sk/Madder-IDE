// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the size the main window opens at: the size of Settings made to fit the screens.

#include "core/window_size.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using vermilion::fit_window_size;
using vermilion::WindowSize;

// "WIDTHxHEIGHT", so that a failure shows both sides.
std::string text(const WindowSize& size) {
    return std::to_string(size.width) + "x" + std::to_string(size.height);
}

std::string fit(WindowSize wanted, const std::vector<WindowSize>& screens) {
    return text(fit_window_size(wanted, screens));
}

TEST(WindowSize, EqualityLooksAtBothSides) {
    EXPECT_TRUE((WindowSize{1100, 700}) == (WindowSize{1100, 700}));
    EXPECT_FALSE((WindowSize{1100, 700}) != (WindowSize{1100, 700}));
    EXPECT_TRUE((WindowSize{1100, 700}) != (WindowSize{1101, 700}));
    EXPECT_TRUE((WindowSize{1100, 700}) != (WindowSize{1100, 701}));
    EXPECT_EQ(text(WindowSize{}), "0x0");
}

TEST(FitWindowSize, ASizeThatFitsStaysAsItIs) {
    EXPECT_EQ(fit({1100, 700}, {{1920, 1080}}), "1100x700");
    EXPECT_EQ(fit({1920, 1080}, {{1920, 1080}}), "1920x1080");
}

TEST(FitWindowSize, EachSideIsCutToTheScreenOnItsOwn) {
    EXPECT_EQ(fit({7680, 4320}, {{1920, 1080}}), "1920x1080");
    EXPECT_EQ(fit({2500, 700}, {{1920, 1080}}), "1920x700");
    EXPECT_EQ(fit({1100, 1500}, {{1920, 1080}}), "1100x1080");
}

TEST(FitWindowSize, ASideIsNeverMadeLarger) {
    EXPECT_EQ(fit({640, 400}, {{3840, 2160}}), "640x400");
    EXPECT_EQ(fit({100, 50}, {{3840, 2160}}), "100x50");
}

TEST(FitWindowSize, TheScreenWithTheGreatestAreaCounts) {
    // 2560 x 600 is the wider screen; 1600 x 1200 has more area.
    EXPECT_EQ(fit({2000, 1000}, {{2560, 600}, {1600, 1200}}), "1600x1000");
    EXPECT_EQ(fit({2000, 1000}, {{1600, 1200}, {2560, 600}}), "1600x1000");
    EXPECT_EQ(fit({3000, 3000}, {{1280, 1024}, {3840, 2160}, {1920, 1080}}), "3000x2160");
}

TEST(FitWindowSize, OfScreensWithTheSameAreaTheFirstCounts) {
    EXPECT_EQ(fit({1200, 1200}, {{1600, 900}, {900, 1600}}), "1200x900");
    EXPECT_EQ(fit({1200, 1200}, {{900, 1600}, {1600, 900}}), "900x1200");
}

TEST(FitWindowSize, WithNoScreenTheWantedSizeStays) {
    EXPECT_EQ(fit({7680, 4320}, {}), "7680x4320");
}

TEST(FitWindowSize, AScreenWithoutASizeIsIgnored) {
    EXPECT_EQ(fit({3000, 3000}, {{0, 1080}, {1920, 0}, {-5, -5}, {1280, 1024}}), "1280x1024");
    EXPECT_EQ(fit({3000, 3000}, {{0, 0}}), "3000x3000");
    EXPECT_EQ(fit({3000, 3000}, {{1920, 0}}), "3000x3000");
    EXPECT_EQ(fit({3000, 3000}, {{0, 1080}}), "3000x3000");
    EXPECT_EQ(fit({3000, 3000}, {{1920, -1080}}), "3000x3000");
    EXPECT_EQ(fit({3000, 3000}, {{-1920, -1080}}), "3000x3000");
    EXPECT_EQ(fit({3000, 3000}, {{-1920, -1080}, {800, 600}}), "800x600");
}

TEST(FitWindowSize, AreasPastTheRangeOfAnIntAreComparedRightly) {
    // 50000 x 50000 is 2,500,000,000, more than an int holds; 40000 x 40000 is 1,600,000,000.
    EXPECT_EQ(fit({70000, 70000}, {{50000, 50000}, {40000, 40000}}), "50000x50000");
    EXPECT_EQ(fit({70000, 70000}, {{40000, 40000}, {50000, 50000}}), "50000x50000");
}

} // namespace
