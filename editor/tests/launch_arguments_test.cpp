// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the arguments of a launch: the --diff option and the file names, split at "--"
// (core/launch_arguments.h).

#include "core/launch_arguments.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace {

using vermilion::LaunchArguments;
using Strings = std::vector<std::string>;

// The launch's arguments for the program "vermilion" followed by `args`, with argv[argc] null.
LaunchArguments split(std::vector<const char*> args) {
    args.insert(args.begin(), "vermilion");
    const int argc = static_cast<int>(args.size());
    args.push_back(nullptr);
    return vermilion::split_launch_arguments(argc, args.data());
}

} // namespace

TEST(LaunchArguments, NoArgumentsGiveNothing) {
    const LaunchArguments launch = split({});
    EXPECT_FALSE(launch.diff);
    EXPECT_TRUE(launch.files.empty());
}

TEST(LaunchArguments, FilesKeepTheirOrder) {
    const LaunchArguments launch = split({"b.txt", "dir/a.txt", "b.txt"});
    EXPECT_FALSE(launch.diff);
    EXPECT_EQ(launch.files, (Strings{"b.txt", "dir/a.txt", "b.txt"}));
}

TEST(LaunchArguments, TheDiffOptionIsNoFile) {
    const LaunchArguments launch = split({"--diff", "a.txt", "b.txt"});
    EXPECT_TRUE(launch.diff);
    EXPECT_EQ(launch.files, (Strings{"a.txt", "b.txt"}));
}

TEST(LaunchArguments, TheDiffOptionMayStandAnywhereAndMoreThanOnce) {
    for (const std::vector<const char*>& args :
         {std::vector<const char*>{"a.txt", "--diff", "b.txt"},
          std::vector<const char*>{"a.txt", "b.txt", "--diff"},
          std::vector<const char*>{"--diff", "a.txt", "--diff", "b.txt"}}) {
        const LaunchArguments launch = split(args);
        EXPECT_TRUE(launch.diff);
        EXPECT_EQ(launch.files, (Strings{"a.txt", "b.txt"}));
    }
}

TEST(LaunchArguments, DoubleDashEndsTheOptions) {
    const LaunchArguments launch = split({"--", "--diff", "a.txt"});
    EXPECT_FALSE(launch.diff);
    EXPECT_EQ(launch.files, (Strings{"--diff", "a.txt"}));
}

TEST(LaunchArguments, TheOptionBeforeTheDoubleDashStillCounts) {
    const LaunchArguments launch = split({"--diff", "a.txt", "--", "-b.txt", "--diff"});
    EXPECT_TRUE(launch.diff);
    EXPECT_EQ(launch.files, (Strings{"a.txt", "-b.txt", "--diff"}));
}

TEST(LaunchArguments, OnlyTheFirstDoubleDashIsDropped) {
    EXPECT_TRUE(split({"--"}).files.empty());
    EXPECT_EQ(split({"a.txt", "--", "b.txt", "--"}).files, (Strings{"a.txt", "b.txt", "--"}));
    EXPECT_EQ(split({"--", "--"}).files, (Strings{"--"}));
}

TEST(LaunchArguments, AnyOtherNameIsAFile) {
    const LaunchArguments launch =
        split({"--help", "-h", "--version", "--make-default", "--revert-default", "-", "--foo"});
    EXPECT_FALSE(launch.diff);
    EXPECT_EQ(launch.files, (Strings{"--help", "-h", "--version", "--make-default",
                                     "--revert-default", "-", "--foo"}));
}

TEST(LaunchArguments, OnlyAWholeArgumentIsTheOption) {
    for (const char* near :
         {"--diffs", "--diff=1", "-diff", "--Diff", "--diff ", " --diff", "./--diff", ""}) {
        const LaunchArguments launch = split({near, "b.txt"});
        EXPECT_FALSE(launch.diff) << '"' << near << '"';
        EXPECT_EQ(launch.files, (Strings{near, "b.txt"})) << '"' << near << '"';
    }
}

TEST(LaunchArguments, OnlyAWholeDoubleDashEndsTheOptions) {
    for (const char* near : {"---", "-- ", " --", "-"}) {
        const LaunchArguments launch = split({near, "--diff", "a.txt"});
        EXPECT_TRUE(launch.diff) << '"' << near << '"';
        EXPECT_EQ(launch.files, (Strings{near, "a.txt"})) << '"' << near << '"';
    }
}

TEST(LaunchArguments, TheProgramsOwnNameNeverCounts) {
    const char* args[] = {"--diff", "a.txt", nullptr};
    const LaunchArguments launch = vermilion::split_launch_arguments(2, args);
    EXPECT_FALSE(launch.diff);
    EXPECT_EQ(launch.files, (Strings{"a.txt"}));
    const char* dashes[] = {"--", "--diff", nullptr};
    EXPECT_TRUE(vermilion::split_launch_arguments(2, dashes).diff);
}

TEST(LaunchArguments, ReadsNoArgumentAtOrPastArgc) {
    const char* args[] = {"vermilion", "a.txt", "--diff", "b.txt", nullptr};
    const LaunchArguments two = vermilion::split_launch_arguments(2, args);
    EXPECT_FALSE(two.diff);
    EXPECT_EQ(two.files, (Strings{"a.txt"}));
    const LaunchArguments three = vermilion::split_launch_arguments(3, args);
    EXPECT_TRUE(three.diff);
    EXPECT_EQ(three.files, (Strings{"a.txt"}));
}

TEST(LaunchArguments, NullEntriesAreSkipped) {
    const char* args[] = {"vermilion", nullptr, "--diff", nullptr, "a.txt", nullptr};
    const LaunchArguments launch = vermilion::split_launch_arguments(5, args);
    EXPECT_TRUE(launch.diff);
    EXPECT_EQ(launch.files, (Strings{"a.txt"}));
}

TEST(LaunchArguments, ANullArgvOrArgcBelowTwoGivesNothing) {
    EXPECT_TRUE(vermilion::split_launch_arguments(3, nullptr).files.empty());
    EXPECT_FALSE(vermilion::split_launch_arguments(3, nullptr).diff);
    const char* args[] = {"vermilion", "--diff", "a.txt", nullptr};
    for (int argc : {1, 0, -1}) {
        const LaunchArguments launch = vermilion::split_launch_arguments(argc, args);
        EXPECT_FALSE(launch.diff) << argc;
        EXPECT_TRUE(launch.files.empty()) << argc;
    }
}
