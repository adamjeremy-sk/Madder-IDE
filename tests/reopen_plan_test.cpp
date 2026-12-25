// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the reopen plan: which of the last tabs' files open, which are skipped, the limit on
// how many are looked at, the line.

#include "core/reopen_plan.h"

#include <gtest/gtest.h>

#include <glib.h>

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/document_list.h"
#include "core/last_tabs.h"
#include "core/open_arguments.h"
#include "open_test_dir.h"

namespace {

using open_test::OpenTestDir;
using vermilion::kReopenLimit;
using vermilion::LastTabs;
using vermilion::PathKind;
using vermilion::plan_reopen;
using vermilion::reopen_message;
using vermilion::ReopenPlan;
using Strings = std::vector<std::string>;
using Kinds = std::map<std::string, PathKind>;

LastTabs tabs_of(const Strings& paths, std::size_t active) {
    LastTabs tabs;
    tabs.paths = paths;
    tabs.active = active;
    return tabs;
}

// Plans with a made-up file system: a path not in `kinds` is a regular file.
ReopenPlan plan(const LastTabs& tabs, const Kinds& kinds = {}) {
    ReopenPlan plan = plan_reopen(tabs);
    for (const std::string& path : Strings(plan.paths)) {
        const auto found = kinds.find(path);
        not_reopened(plan, path, found == kinds.end() ? PathKind::File : found->second);
    }
    return plan;
}

TEST(PlanReopen, EveryRegularFileOpensInOrder) {
    const ReopenPlan result = plan(tabs_of({"/d/a.txt", "/d/b.txt", "/d/c.txt"}, 1));
    EXPECT_EQ(result.paths, (Strings{"/d/a.txt", "/d/b.txt", "/d/c.txt"}));
    EXPECT_TRUE(result.messages.empty());
    EXPECT_EQ(result.active, std::optional<std::string>("/d/b.txt"));
}

TEST(PlanReopen, SkippedFilesAreNamedByTheirFullPath) {
    const ReopenPlan result = plan(tabs_of({"/d/missing.txt", "/d/old", "/d/fifo", "/d/ok.txt"}, 3),
                                   {{"/d/missing.txt", PathKind::Missing},
                                    {"/d/old", PathKind::Directory},
                                    {"/d/fifo", PathKind::Other}});
    EXPECT_EQ(result.paths, (Strings{"/d/ok.txt"}));
    EXPECT_EQ(result.messages,
              (Strings{"/d/missing.txt does not exist", "/d/old is a directory, not a file",
                       "/d/fifo is not a regular file"}));
    EXPECT_EQ(result.active, std::optional<std::string>("/d/ok.txt"));
}

TEST(PlanReopen, ASkippedActiveFileGivesTheFirstThatOpens) {
    const ReopenPlan result =
        plan(tabs_of({"/d/gone.txt", "/d/a.txt", "/d/b.txt", "/d/c.txt"}, 2),
             {{"/d/gone.txt", PathKind::Missing}, {"/d/b.txt", PathKind::Missing}});
    EXPECT_EQ(result.paths, (Strings{"/d/a.txt", "/d/c.txt"}));
    EXPECT_EQ(result.active, std::optional<std::string>("/d/a.txt"));
}

TEST(PlanReopen, NothingThatOpensGivesNoActivePath) {
    const ReopenPlan result =
        plan(tabs_of({"/d/a.txt", "/d/b"}, 1),
             {{"/d/a.txt", PathKind::Missing}, {"/d/b", PathKind::Directory}});
    EXPECT_TRUE(result.paths.empty());
    EXPECT_EQ(result.messages.size(), 2u);
    EXPECT_EQ(result.active, std::nullopt);
}

TEST(PlanReopen, APathMetAgainOpensOnce) {
    ReopenPlan result = plan(tabs_of({"/d/a.txt", "/d/b.txt", "/d/a.txt"}, 2));
    EXPECT_EQ(result.paths, (Strings{"/d/a.txt", "/d/b.txt"}));
    EXPECT_TRUE(result.messages.empty());
    EXPECT_EQ(result.active, std::optional<std::string>("/d/a.txt"));
    result = plan(tabs_of({"/d/a.txt", "/d/b.txt", "/d/a.txt"}, 1));
    EXPECT_EQ(result.active, std::optional<std::string>("/d/b.txt"));
    result = plan(tabs_of({"/d/a.txt", "/d/b.txt", "/d/b.txt"}, 2));
    EXPECT_EQ(result.paths, (Strings{"/d/a.txt", "/d/b.txt"}));
    EXPECT_EQ(result.active, std::optional<std::string>("/d/b.txt"));
}

TEST(PlanReopen, NoTabsPlanNothing) {
    const ReopenPlan result = plan(LastTabs{});
    EXPECT_TRUE(result.paths.empty());
    EXPECT_TRUE(result.messages.empty());
    EXPECT_EQ(result.active, std::nullopt);
    EXPECT_EQ(reopen_message(result), std::string(""));
}

TEST(PlanReopen, ANameThatIsNotUtf8IsShownReadably) {
    const ReopenPlan result =
        plan(tabs_of({"/tmp/caf\xe9.txt"}, 0), {{"/tmp/caf\xe9.txt", PathKind::Missing}});
    ASSERT_EQ(result.messages.size(), 1u);
    EXPECT_EQ(result.messages[0], std::string("/tmp/caf\xef\xbf\xbd.txt does not exist"));
    EXPECT_TRUE(g_utf8_validate(result.messages[0].c_str(), -1, nullptr));
}

// The paths /d/0.txt to /d/<count - 1>.txt.
Strings numbered(std::size_t count) {
    Strings paths;
    for (std::size_t i = 0; i < count; ++i) {
        paths.push_back("/d/" + std::to_string(i) + ".txt");
    }
    return paths;
}

// The plan before anything was looked at, with the paths that will be.
ReopenPlan plan_looking(const LastTabs& tabs, Strings& looked_at) {
    const ReopenPlan plan = plan_reopen(tabs);
    looked_at = plan.paths;
    return plan;
}

TEST(PlanReopen, OnlyTheFirstFiftyTabsAreLookedAtAndTheRestCounted) {
    ASSERT_EQ(kReopenLimit, 50u);
    const Strings all = numbered(60);
    Strings looked_at;
    const ReopenPlan result = plan_looking(tabs_of(all, 3), looked_at);
    EXPECT_EQ(result.paths, Strings(all.begin(), all.begin() + 50));
    EXPECT_EQ(looked_at, result.paths);
    EXPECT_EQ(result.over_limit, 10u);
    EXPECT_EQ(result.active, std::optional<std::string>(all[3]));
}

TEST(PlanReopen, AnActiveTabPastTheLimitTakesTheLastPlace) {
    const Strings all = numbered(60);
    Strings looked_at;
    const ReopenPlan result = plan_looking(tabs_of(all, 55), looked_at);
    Strings expected(all.begin(), all.begin() + 49);
    expected.push_back(all[55]);
    EXPECT_EQ(result.paths, expected);
    EXPECT_EQ(looked_at, expected);
    EXPECT_EQ(result.over_limit, 10u);
    EXPECT_EQ(result.active, std::optional<std::string>(all[55]));
}

TEST(PlanReopen, FiftyTabsAreAllLookedAtAndFiftyOneAreNot) {
    const Strings fifty = numbered(50);
    Strings looked_at;
    const ReopenPlan whole = plan_looking(tabs_of(fifty, 49), looked_at);
    EXPECT_EQ(whole.paths, fifty);
    EXPECT_EQ(whole.over_limit, 0u);
    EXPECT_EQ(whole.active, std::optional<std::string>(fifty[49]));
    EXPECT_EQ(reopen_message(whole), std::string(""));

    const Strings fifty_one = numbered(51);
    looked_at.clear();
    const ReopenPlan over = plan_looking(tabs_of(fifty_one, 50), looked_at);
    Strings expected(fifty_one.begin(), fifty_one.begin() + 49);
    expected.push_back(fifty_one[50]);
    EXPECT_EQ(over.paths, expected);
    EXPECT_EQ(over.over_limit, 1u);
    EXPECT_EQ(over.active, std::optional<std::string>(fifty_one[50]));
}

TEST(PlanReopen, AnActivePlaceOutOfRangeKeepsTheFirstFifty) {
    const Strings all = numbered(60);
    Strings looked_at;
    const ReopenPlan result = plan_looking(tabs_of(all, 60), looked_at);
    EXPECT_EQ(result.paths, Strings(all.begin(), all.begin() + 50));
    EXPECT_EQ(result.over_limit, 10u);
    EXPECT_EQ(result.active, std::optional<std::string>(all[0]));
}

TEST(ReopenMessage, TheTabsOverTheLimitAreCounted) {
    ReopenPlan result;
    result.over_limit = 1;
    EXPECT_EQ(reopen_message(result), std::string("Not reopened: 1 file over the limit of 50"));
    result.over_limit = 70;
    EXPECT_EQ(reopen_message(result), std::string("Not reopened: 70 files over the limit of 50"));
    result.messages = {"/d/a.txt does not exist"};
    EXPECT_EQ(reopen_message(result),
              std::string("Not reopened: /d/a.txt does not exist; 70 files over the limit of 50"));
}

TEST(ReopenMessage, TheLineJoinsTheSkippedFiles) {
    ReopenPlan result;
    EXPECT_EQ(reopen_message(result), std::string(""));
    result.messages = {"/d/a.txt does not exist"};
    EXPECT_EQ(reopen_message(result), std::string("Not reopened: /d/a.txt does not exist"));
    result.messages.push_back("/d/old is a directory, not a file");
    EXPECT_EQ(reopen_message(result), std::string("Not reopened: /d/a.txt does not exist; /d/old "
                                                  "is a directory, not a file"));
}

TEST(ReopenMessage, OpenedFilesAreNotNamed) {
    const ReopenPlan result =
        plan(tabs_of({"/d/a.txt", "/d/gone.txt"}, 0), {{"/d/gone.txt", PathKind::Missing}});
    EXPECT_EQ(reopen_message(result), std::string("Not reopened: /d/gone.txt does not exist"));
}

// The opener's answers for real files.
class ReopenPlanDir : public OpenTestDir {};

TEST_F(ReopenPlanDir, TheOpenersLooksSortRealFiles) {
    const std::string kept = make_file("kept.txt");
    const std::string folder = make_dir("old");
    const std::string gone = path_of("gone.txt");
    ReopenPlan result = plan_reopen(tabs_of({gone, kept, folder}, 0));
    EXPECT_EQ(result.active, std::optional<std::string>(gone));
    for (const std::string& path : {gone, kept, folder}) {
        not_reopened(result, path, vermilion::look_at_path(path).kind);
    }
    EXPECT_EQ(result.paths, (Strings{kept}));
    EXPECT_EQ(result.messages,
              (Strings{gone + " does not exist", folder + " is a directory, not a file"}));
    EXPECT_EQ(result.active, std::optional<std::string>(kept));
    EXPECT_EQ(reopen_message(result), "Not reopened: " + gone + " does not exist; " + folder +
                                          " is a directory, not a file");
}

// Which tab a start selects, with the files that come and the ones that are still waited for.
class TabToSelectTest : public ::testing::Test {
protected:
    vermilion::DocumentId open(const std::string& path) {
        const std::optional<vermilion::DocumentId> front = list_.active();
        const vermilion::DocumentId id = list_.add_file(path, path, {}, false);
        if (front) {
            list_.set_active(*front); // it opened behind
        }
        return id;
    }

    // As the window does: the chosen tab is in front afterwards.
    std::optional<vermilion::DocumentId> ask(const Strings& waiting) {
        const std::optional<vermilion::DocumentId> chosen = tab_to_select(plan_, list_, waiting);
        if (chosen) {
            list_.set_active(*chosen);
        }
        return chosen;
    }

    using Id = std::optional<vermilion::DocumentId>;
    using Path = std::optional<std::string>;
    vermilion::DocumentList list_;
    ReopenPlan plan_ = plan_reopen(tabs_of({"/one", "/slow", "/two"}, 1));
};

TEST_F(TabToSelectTest, TheActiveTabOnce) {
    open("/one");
    const Id slow = open("/slow");
    open("/two");
    EXPECT_EQ(ask({}), slow);
    EXPECT_EQ(ask({}), std::nullopt);
}

TEST_F(TabToSelectTest, ALateActiveTabComesToTheFront) {
    const Id one = open("/one");
    open("/two");
    EXPECT_EQ(ask({"/slow"}), one);
    EXPECT_EQ(active_not_come(plan_, list_), Path("/slow"));
    EXPECT_EQ(ask({"/slow"}), std::nullopt);
    const Id slow = open("/slow");
    EXPECT_EQ(ask({}), slow);
    EXPECT_EQ(active_not_come(plan_, list_), std::nullopt);
}

TEST_F(TabToSelectTest, ThePersonWhoTypedOrChangedTheTabKeepsIt) {
    const Id one = open("/one");
    const Id two = open("/two");
    ReopenPlan other = plan_;
    EXPECT_EQ(ask({"/slow"}), one);
    list_.set_modified(*one, true);
    EXPECT_EQ(active_not_come(plan_, list_), std::nullopt);
    open("/slow");
    EXPECT_EQ(ask({}), std::nullopt);
    list_.set_modified(*one, false);
    EXPECT_EQ(ask({}), std::nullopt) << "given up for good";
    other.stand_in = one;
    list_.set_active(*two);
    EXPECT_EQ(active_not_come(other, list_), std::nullopt);
    EXPECT_EQ(tab_to_select(other, list_, {}), std::nullopt);
}

// Every tab is silent: the blank page stands in, and the first file that comes takes its place.
TEST_F(TabToSelectTest, TheBlankPageStandsInUntilAFileComes) {
    const Id blank = list_.add_untitled();
    EXPECT_EQ(active_not_come(plan_, list_), Path("/slow")) << "before the opener is idle";
    EXPECT_EQ(ask({"/one", "/slow", "/two"}), std::nullopt);
    EXPECT_EQ(active_not_come(plan_, list_), Path("/slow"));
    const Id two = open("/two");
    list_.close(*blank);
    ASSERT_EQ(list_.active(), two);
    EXPECT_EQ(ask({"/one", "/slow"}), std::nullopt);
    EXPECT_EQ(active_not_come(plan_, list_), Path("/slow"));
    const Id slow = open("/slow");
    EXPECT_EQ(ask({"/one"}), slow);
}

TEST_F(TabToSelectTest, AnActiveTabThatIsGoneIsNotWaitedFor) {
    const Id one = open("/one");
    EXPECT_EQ(ask({"/slow", "/two"}), one);
    not_reopened(plan_, "/slow", PathKind::Missing);
    open("/two");
    EXPECT_EQ(ask({}), one);
    EXPECT_FALSE(plan_.active.has_value());
}

} // namespace
