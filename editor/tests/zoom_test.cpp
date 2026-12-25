// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the zoom's steps.

#include <gtest/gtest.h>

#include <vector>

#include "core/zoom.h"

namespace {

using namespace vermilion;

TEST(ZoomTest, InAndOutTakeTheSameSteps) {
    const std::vector<int> steps = {50, 60, 70, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300};
    for (std::size_t i = 0; i + 1 < steps.size(); ++i) {
        EXPECT_EQ(zoom_in(steps[i]), steps[i + 1]);
        EXPECT_EQ(zoom_out(steps[i + 1]), steps[i]);
    }
}

TEST(ZoomTest, TheEndsStay) {
    EXPECT_EQ(zoom_in(kZoomMost), kZoomMost);
    EXPECT_EQ(zoom_out(kZoomLeast), kZoomLeast);
    EXPECT_EQ(zoom_in(100000), kZoomMost);
    EXPECT_EQ(zoom_out(-5), kZoomLeast);
}

// The preview's whole page can be shown at any size.
TEST(ZoomTest, FromBetweenTwoStepsToTheNearestOnThatSide) {
    EXPECT_EQ(zoom_in(67), 70);
    EXPECT_EQ(zoom_out(67), 60);
    EXPECT_EQ(zoom_in(10), 50);
    EXPECT_EQ(zoom_out(1000), 300);
}

} // namespace
