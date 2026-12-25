// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of what a text is indented with, and of what the Tab key types there.

#include <gtest/gtest.h>

#include <optional>
#include <string>

#include "core/indent_style.h"

namespace {

using namespace vermilion;

constexpr auto kSpaces = IndentStyle::Spaces;
constexpr auto kTabs = IndentStyle::Tabs;

TEST(IndentStyleTest, TheWordsOfSettings) {
    EXPECT_STREQ(indent_style_id(kSpaces), "spaces");
    EXPECT_STREQ(indent_style_id(kTabs), "tabs");
    EXPECT_EQ(parse_indent_style("tabs"), kTabs);
    EXPECT_EQ(parse_indent_style("spaces"), kSpaces);
    EXPECT_EQ(parse_indent_style("Tabs"), kSpaces);
    EXPECT_EQ(parse_indent_style(""), kSpaces);
}

TEST(IndentStyleTest, TheLargerNumberOfLinesWins) {
    EXPECT_EQ(indent_style_of("a {\n\tb;\n}\n"), kTabs);
    EXPECT_EQ(indent_style_of("a {\n    b;\n}\n"), kSpaces);
    EXPECT_EQ(indent_style_of("a\n  b\n  c\n\td\n"), kSpaces);
    EXPECT_EQ(indent_style_of("a\n  b\n\tc\n\td"), kTabs);
    EXPECT_EQ(indent_style_of("\tfirst line"), kTabs);
}

TEST(IndentStyleTest, NothingWithoutAnIndentedLineOrWithAsManyOfEach) {
    EXPECT_EQ(indent_style_of(""), std::nullopt);
    EXPECT_EQ(indent_style_of("one\ntwo\n"), std::nullopt);
    EXPECT_EQ(indent_style_of("\ta\n  b\n"), std::nullopt);
}

TEST(IndentStyleTest, LinesOfBlanksAndOneSpaceAloneDoNotCount) {
    EXPECT_EQ(indent_style_of("\t\t\n\t\r\n    \n\n"), std::nullopt);
    EXPECT_EQ(indent_style_of("/*\n * a\n * b\n */\nx\n\ty\n"), kTabs);
    EXPECT_EQ(indent_style_of(" \tx\n"), std::nullopt);
}

TEST(IndentStyleTest, OnlyTheStartOfALongTextCounts) {
    std::string text;
    while (text.size() < kIndentLookBytes) {
        text += "\tone\n";
    }
    for (int i = 0; i < 100000; ++i) {
        text += "  two\n";
    }
    EXPECT_EQ(indent_style_of(text), kTabs);
}

TEST(IndentStyleTest, AMakefileTakesTabsWhateverElse) {
    for (const char* id : {"makefile", "automake"}) {
        EXPECT_EQ(indent_style_for(id, std::nullopt, kSpaces), kTabs) << id;
        EXPECT_EQ(indent_style_for(id, kSpaces, kSpaces), kTabs) << id;
    }
}

TEST(IndentStyleTest, ADocumentKeepsItsOwnAndSettingsDecideForTheOthers) {
    EXPECT_EQ(indent_style_for("cpp", kTabs, kSpaces), kTabs);
    EXPECT_EQ(indent_style_for("cpp", kSpaces, kTabs), kSpaces);
    EXPECT_EQ(indent_style_for("cpp", std::nullopt, kTabs), kTabs);
    EXPECT_EQ(indent_style_for("", std::nullopt, kSpaces), kSpaces);
}

} // namespace
