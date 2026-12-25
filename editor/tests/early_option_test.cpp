// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the options answered before GTK starts (core/early_option.h).

#include <gtest/gtest.h>

#include <vector>

#include "core/early_option.h"

namespace {

using vermilion::EarlyOption;

// main()'s arguments for the program "vermilion" followed by `args`, with argv[argc] null.
EarlyOption sort(std::vector<const char*> args) {
    args.insert(args.begin(), "vermilion");
    const int argc = static_cast<int>(args.size());
    args.push_back(nullptr);
    return vermilion::early_option(argc, args.data());
}

} // namespace

TEST(EarlyOption, NoArgumentsIsNone) {
    EXPECT_EQ(sort({}), EarlyOption::None);
}

TEST(EarlyOption, HelpIsHelp) {
    EXPECT_EQ(sort({"--help"}), EarlyOption::Help);
}

TEST(EarlyOption, ShortHelpIsHelp) {
    EXPECT_EQ(sort({"-h"}), EarlyOption::Help);
}

TEST(EarlyOption, VersionIsVersion) {
    EXPECT_EQ(sort({"--version"}), EarlyOption::Version);
}

TEST(EarlyOption, MakeDefaultIsMakeDefault) {
    EXPECT_EQ(sort({"--make-default"}), EarlyOption::MakeDefault);
}

TEST(EarlyOption, RevertDefaultIsRevertDefault) {
    EXPECT_EQ(sort({"--revert-default"}), EarlyOption::RevertDefault);
}

TEST(EarlyOption, TheDefaultOptionsCountOnlyAlone) {
    EXPECT_EQ(sort({"a.txt", "--revert-default", "--make-default"}), EarlyOption::None);
    EXPECT_EQ(sort({"--make-default", "--help"}), EarlyOption::Help);
    EXPECT_EQ(sort({"--version", "--make-default"}), EarlyOption::Version);
    EXPECT_EQ(sort({"--revert-default", "-h"}), EarlyOption::Help);
}

TEST(EarlyOption, AFileNamedLikeADefaultOptionChangesNothing) {
    // `vermilion *` in a folder that holds a file named like the option (LB-5).
    for (const std::vector<const char*>& args :
         {std::vector<const char*>{"--make-default", "a.txt"},
          std::vector<const char*>{"a.txt", "--make-default"},
          std::vector<const char*>{"--revert-default", "b.txt"},
          std::vector<const char*>{"a.txt", "--revert-default", "b.txt"},
          std::vector<const char*>{"--make-default", "--make-default"},
          std::vector<const char*>{"--make-default", "--revert-default"},
          std::vector<const char*>{"--", "--make-default"},
          std::vector<const char*>{"--make-default", "--"},
          std::vector<const char*>{"--diff", "--make-default", "a.txt"}}) {
        EXPECT_EQ(sort(args), EarlyOption::None) << args.size() << " arguments";
    }
}

TEST(EarlyOption, OnlyWholeDefaultOptionsCount) {
    for (const char* near : {"--make-defaults", "--make-default=1", "-make-default", "--make",
                             "--revert", "--revert-defaults", "--Revert-Default", "--default"}) {
        EXPECT_EQ(sort({near}), EarlyOption::None) << '"' << near << '"';
    }
}

TEST(EarlyOption, FilesAndDiffAreNone) {
    EXPECT_EQ(sort({"a.txt", "b.txt"}), EarlyOption::None);
    EXPECT_EQ(sort({"--diff", "a.txt", "b.txt"}), EarlyOption::None);
}

TEST(EarlyOption, AnOptionAfterFilesStillCounts) {
    EXPECT_EQ(sort({"a.txt", "b.txt", "--help"}), EarlyOption::Help);
    EXPECT_EQ(sort({"a.txt", "--version", "b.txt"}), EarlyOption::Version);
}

TEST(EarlyOption, HelpWinsOverDiffWhereverItStands) {
    EXPECT_EQ(sort({"--diff", "a.txt", "--help"}), EarlyOption::Help);
    EXPECT_EQ(sort({"-h", "--diff", "a.txt", "b.txt"}), EarlyOption::Help);
}

TEST(EarlyOption, TheFirstEarlyOptionWins) {
    EXPECT_EQ(sort({"--version", "--help"}), EarlyOption::Version);
    EXPECT_EQ(sort({"-h", "--version"}), EarlyOption::Help);
    EXPECT_EQ(sort({"a.txt", "--version", "-h"}), EarlyOption::Version);
}

TEST(EarlyOption, OnlyAWholeArgumentIsAnOption) {
    for (const char* near :
         {"--helper", "--help=1", "-help", "--Help", "-H", "-hv", "--help ", " --help", "./--help",
          "--versio", "--version=1", "--VERSION", "-version", "./--version", ""}) {
        EXPECT_EQ(sort({near}), EarlyOption::None) << '"' << near << '"';
    }
}

TEST(EarlyOption, VersionHasNoShortForm) {
    EXPECT_EQ(sort({"-v"}), EarlyOption::None);
    EXPECT_EQ(sort({"-V"}), EarlyOption::None);
}

TEST(EarlyOption, DoubleDashEndsTheOptions) {
    EXPECT_EQ(sort({"--"}), EarlyOption::None);
    EXPECT_EQ(sort({"--", "--help"}), EarlyOption::None);
    EXPECT_EQ(sort({"--", "-h", "--version"}), EarlyOption::None);
    EXPECT_EQ(sort({"a.txt", "--", "--version"}), EarlyOption::None);
    EXPECT_EQ(sort({"--diff", "a.txt", "--", "-h"}), EarlyOption::None);
}

TEST(EarlyOption, AnOptionBeforeTheDoubleDashStillCounts) {
    EXPECT_EQ(sort({"--help", "--", "a.txt"}), EarlyOption::Help);
    EXPECT_EQ(sort({"a.txt", "--version", "--", "--help"}), EarlyOption::Version);
    EXPECT_EQ(sort({"-h", "--", "--"}), EarlyOption::Help);
}

TEST(EarlyOption, OnlyAWholeDoubleDashEndsTheOptions) {
    for (const char* near : {"---", "-- ", " --", "--=", "-"}) {
        EXPECT_EQ(sort({near, "--help"}), EarlyOption::Help) << '"' << near << '"';
    }
}

TEST(EarlyOption, TheProgramsOwnNameNeverCounts) {
    const char* help_named[] = {"--help", nullptr};
    EXPECT_EQ(vermilion::early_option(1, help_named), EarlyOption::None);
    const char* version_named[] = {"--version", "a.txt", nullptr};
    EXPECT_EQ(vermilion::early_option(2, version_named), EarlyOption::None);
}

TEST(EarlyOption, ReadsNoArgumentAtOrPastArgc) {
    const char* args[] = {"vermilion", "a.txt", "--help", "--version", nullptr};
    EXPECT_EQ(vermilion::early_option(2, args), EarlyOption::None);
    EXPECT_EQ(vermilion::early_option(3, args), EarlyOption::Help);
    const char* make[] = {"vermilion", "--make-default", "a.txt", nullptr};
    EXPECT_EQ(vermilion::early_option(2, make), EarlyOption::MakeDefault);
    EXPECT_EQ(vermilion::early_option(3, make), EarlyOption::None);
}

TEST(EarlyOption, ArgcBelowTwoIsNone) {
    const char* args[] = {"vermilion", "--help", nullptr};
    EXPECT_EQ(vermilion::early_option(1, args), EarlyOption::None);
    EXPECT_EQ(vermilion::early_option(0, args), EarlyOption::None);
    EXPECT_EQ(vermilion::early_option(-1, args), EarlyOption::None);
}

TEST(EarlyOption, NullEntriesAreSkipped) {
    const char* args[] = {"vermilion", nullptr, "--version", nullptr};
    EXPECT_EQ(vermilion::early_option(3, args), EarlyOption::Version);
    const char* only_null[] = {nullptr, nullptr, nullptr};
    EXPECT_EQ(vermilion::early_option(2, only_null), EarlyOption::None);
    const char* null_then_revert[] = {"vermilion", nullptr, "--revert-default", nullptr};
    EXPECT_EQ(vermilion::early_option(3, null_then_revert), EarlyOption::None);
}

TEST(EarlyOption, ANullArgvIsNone) {
    EXPECT_EQ(vermilion::early_option(3, nullptr), EarlyOption::None);
}

TEST(EarlyOption, TheOptionNames) {
    EXPECT_EQ(vermilion::kHelpOption, "--help");
    EXPECT_EQ(vermilion::kShortHelpOption, "-h");
    EXPECT_EQ(vermilion::kVersionOption, "--version");
    EXPECT_EQ(vermilion::kMakeDefaultOption, "--make-default");
    EXPECT_EQ(vermilion::kRevertDefaultOption, "--revert-default");
    EXPECT_EQ(vermilion::kEndOfOptions, "--");
}
