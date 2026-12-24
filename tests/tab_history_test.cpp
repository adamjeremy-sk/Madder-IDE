// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the order in which the person was in the tabs: the last one, tabs that close, and the
// tabs that a start reopened (LB-41).

#include "core/tab_history.h"

#include <gtest/gtest.h>

#include <optional>

#include "core/document_list.h"

namespace {

using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::TabHistory;

// Three untitled documents, each active in its turn: the last one is in front.
class TabHistoryTest : public ::testing::Test {
protected:
    TabHistoryTest() {
        for (DocumentId* id : {&a_, &b_, &c_}) {
            *id = list_.add_untitled();
            history_.follow(list_);
        }
    }

    void go_to(DocumentId id) {
        list_.set_active(id);
        history_.follow(list_);
    }

    void close(DocumentId id) {
        list_.close(id);
        history_.follow(list_);
    }

    DocumentList list_;
    TabHistory history_;
    DocumentId a_ = 0;
    DocumentId b_ = 0;
    DocumentId c_ = 0;
};

TEST(TabHistory, OneTabHasNoLastTab) {
    DocumentList list;
    TabHistory history;
    history.follow(list);
    EXPECT_EQ(history.last(), std::nullopt);
    list.add_untitled();
    history.follow(list);
    EXPECT_EQ(history.last(), std::nullopt);
}

TEST_F(TabHistoryTest, TheLastTabIsTheOneBefore) {
    EXPECT_EQ(history_.last(), std::optional<DocumentId>(b_));
    go_to(a_);
    EXPECT_EQ(history_.last(), std::optional<DocumentId>(c_));
    go_to(c_);
    EXPECT_EQ(history_.last(), std::optional<DocumentId>(a_));
}

TEST_F(TabHistoryTest, FollowingAgainChangesNothing) {
    go_to(a_);
    history_.follow(list_);
    history_.follow(list_);
    EXPECT_EQ(history_.last(), std::optional<DocumentId>(c_));
}

// The marked tab is closed: the mark goes to the tab the person was in before it.
TEST_F(TabHistoryTest, WhenTheLastTabClosesTheOneBeforeItIsLast) {
    go_to(a_); // a, c, b
    close(c_);
    EXPECT_EQ(history_.last(), std::optional<DocumentId>(b_));
    close(b_);
    EXPECT_EQ(history_.last(), std::nullopt);
}

// The list goes to the neighbour, wherever that is in the order.
TEST_F(TabHistoryTest, WhenTheActiveTabClosesItsNeighbourIsInFront) {
    go_to(a_);
    go_to(c_); // c, a, b
    close(c_); // b, the neighbour, comes to the front
    ASSERT_EQ(list_.active(), std::optional<DocumentId>(b_));
    EXPECT_EQ(history_.last(), std::optional<DocumentId>(a_));
}

TEST_F(TabHistoryTest, TheTabsThatAStartReopenedAreForgotten) {
    go_to(b_);
    history_.forget_others();
    EXPECT_EQ(history_.last(), std::nullopt);
    go_to(a_);
    EXPECT_EQ(history_.last(), std::optional<DocumentId>(b_));
}

} // namespace
