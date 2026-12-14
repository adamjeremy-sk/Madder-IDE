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

#include "core/last_tabs.h"
#include "core/open_arguments.h"
#include "open_test_dir.h"

namespace {

using open_test::OpenTestDir;
using vermilion::classify_path;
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
    return plan_reopen(tabs, [&kinds](const std::string& path) {
        auto found = kinds.find(path);
        return found == kinds.end() ? PathKind::File : found->second;
    });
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

// Plans with every path a regular file, keeping each path classified in `looked_at`.
ReopenPlan plan_looking(const LastTabs& tabs, Strings& looked_at) {
    return plan_reopen(tabs, [&looked_at](const std::string& path) {
        looked_at.push_back(path);
        return PathKind::File;
    });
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

// A real folder, for classify_path.
class ReopenPlanDir : public OpenTestDir {};

TEST_F(ReopenPlanDir, TheProgramsClassifySortsRealFiles) {
    const std::string kept = make_file("kept.txt");
    const std::string folder = make_dir("old");
    const std::string gone = path_of("gone.txt");
    const ReopenPlan result = plan_reopen(tabs_of({gone, kept, folder}, 0), classify_path);
    EXPECT_EQ(result.paths, (Strings{kept}));
    EXPECT_EQ(result.messages,
              (Strings{gone + " does not exist", folder + " is a directory, not a file"}));
    EXPECT_EQ(result.active, std::optional<std::string>(kept));
    EXPECT_EQ(reopen_message(result), "Not reopened: " + gone + " does not exist; " + folder +
                                          " is a directory, not a file");
}

} // namespace
