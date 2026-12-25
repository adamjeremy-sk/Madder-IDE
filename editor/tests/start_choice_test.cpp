// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the start choice: its words in settings.ini and how they are read back.

#include "core/start_choice.h"

#include <gtest/gtest.h>

#include <string>

namespace {

using vermilion::parse_start_choice;
using vermilion::start_choice_id;
using vermilion::StartChoice;

TEST(StartChoice, TheApprovedWords) {
    EXPECT_EQ(std::string(start_choice_id(StartChoice::BlankPage)), std::string("blank_page"));
    EXPECT_EQ(std::string(start_choice_id(StartChoice::ReopenTabs)), std::string("reopen_tabs"));
}

TEST(StartChoice, EveryChoiceRoundTrips) {
    for (StartChoice choice : {StartChoice::BlankPage, StartChoice::ReopenTabs}) {
        EXPECT_EQ(parse_start_choice(start_choice_id(choice)), choice);
    }
}

TEST(StartChoice, CaseAndBlanksAroundTheWordDoNotMatter) {
    EXPECT_EQ(parse_start_choice("REOPEN_TABS"), StartChoice::ReopenTabs);
    EXPECT_EQ(parse_start_choice("Reopen_Tabs"), StartChoice::ReopenTabs);
    EXPECT_EQ(parse_start_choice(" \treopen_tabs\t "), StartChoice::ReopenTabs);
    EXPECT_EQ(parse_start_choice("  Blank_Page "), StartChoice::BlankPage);
}

TEST(StartChoice, AnythingElseIsABlankPage) {
    const char* const texts[] = {"",
                                 " ",
                                 "reopen",
                                 "reopen tabs",
                                 "reopen-tabs",
                                 "reopen_tabs_",
                                 "xreopen_tabs",
                                 "blank_window",
                                 "1",
                                 "reopen_tabs\n",
                                 "\nreopen_tabs"};
    for (const char* text : texts) {
        EXPECT_EQ(parse_start_choice(text), StartChoice::BlankPage) << "'" << text << "'";
    }
}

} // namespace
