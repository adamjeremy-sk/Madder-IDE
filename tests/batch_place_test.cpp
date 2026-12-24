// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the place of a late file among the tabs, and of the kept list that holds the tabs that
// have not come back (LB-31).

#include "core/batch_place.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/last_tabs.h"

namespace {

using vermilion::batch_place;
using vermilion::keep_waiting_tab;
using vermilion::LastTabs;
using Strings = std::vector<std::string>;

const Strings kBatch = {"/a", "/b", "/c", "/d"};

TEST(BatchPlace, AfterTheNearestFileBefore) {
    EXPECT_EQ(batch_place({"/a", "/b", "/d"}, kBatch, "/c"), 2u);
    EXPECT_EQ(batch_place({"/a", "/d"}, kBatch, "/c"), 1u);
}

TEST(BatchPlace, BeforeTheNearestFileAfterWhenNoneIsBefore) {
    EXPECT_EQ(batch_place({"/x", "/c", "/d"}, kBatch, "/a"), 1u);
}

TEST(BatchPlace, AtTheEndWithoutANeighbour) {
    EXPECT_EQ(batch_place({}, kBatch, "/a"), 0u);
    EXPECT_EQ(batch_place({"/x", ""}, kBatch, "/a"), 2u);
    EXPECT_EQ(batch_place({"/x"}, kBatch, "/not-in-the-batch"), 1u);
}

// The person has moved the tabs since: the file still goes next to its neighbour.
TEST(BatchPlace, FollowsTabsThatWereMoved) {
    EXPECT_EQ(batch_place({"/d", "", "/b", "/x"}, kBatch, "/c"), 3u);
}

LastTabs tabs_of(const Strings& paths, std::size_t active) {
    LastTabs tabs;
    tabs.paths = paths;
    tabs.active = active;
    return tabs;
}

TEST(KeepWaitingTab, GoesBackToItsPlaceAndTheActiveTabStays) {
    LastTabs tabs = tabs_of({"/a", "/d"}, 1);
    keep_waiting_tab(tabs, kBatch, "/b");
    keep_waiting_tab(tabs, kBatch, "/c");
    EXPECT_EQ(tabs, tabs_of({"/a", "/b", "/c", "/d"}, 3));
}

TEST(KeepWaitingTab, BehindTheActiveTabItMovesNothing) {
    LastTabs tabs = tabs_of({"/a", "/b"}, 0);
    keep_waiting_tab(tabs, kBatch, "/c");
    EXPECT_EQ(tabs, tabs_of({"/a", "/b", "/c"}, 0));
}

TEST(KeepWaitingTab, AnEmptyListAndATabThatIsThere) {
    LastTabs tabs;
    keep_waiting_tab(tabs, kBatch, "/b");
    EXPECT_EQ(tabs, tabs_of({"/b"}, 0));
    keep_waiting_tab(tabs, kBatch, "/b");
    EXPECT_EQ(tabs, tabs_of({"/b"}, 0));
    keep_waiting_tab(tabs, kBatch, "/a");
    EXPECT_EQ(tabs, tabs_of({"/a", "/b"}, 1));
}

} // namespace
