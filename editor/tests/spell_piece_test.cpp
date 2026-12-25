// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the misspelt words of a piece of a document: regions, characters and the stop.

#include <gtest/gtest.h>

#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "core/spell_piece.h"

namespace {

using vermilion::CharRange;
using vermilion::misspelt_in;
using vermilion::SpellRules;

using Ranges = std::vector<CharRange>;

// A dictionary that knows the words of a set.
struct Known {
    std::set<std::string> words;
    std::vector<std::string>* asked = nullptr;

    bool operator()(std::string_view word) const {
        if (asked != nullptr) {
            asked->emplace_back(word);
        }
        return words.count(std::string(word)) != 0;
    }
};

bool never() {
    return false;
}

TEST(SpellPiece, OnlyTheRegionsAreChecked) {
    // // A coment\nint wrold = 0; /* mispeled */
    const std::string text = "// A coment\nint wrold = 0; /* mispeled */";
    const Known known{{"A"}};
    const Ranges found =
        misspelt_in(text, {CharRange{0, 11}, CharRange{27, 41}}, SpellRules::Code, known, never);
    EXPECT_EQ(found, (Ranges{CharRange{5, 11}, CharRange{30, 38}}));
    EXPECT_EQ(text.substr(5, 6), "coment");
    EXPECT_EQ(text.substr(30, 8), "mispeled");
}

TEST(SpellPiece, RangesAreCharactersNotBytes) {
    // "na\u00efve" is 5 characters and 6 bytes; "\u4e2d\u6587" 2 characters and 6 bytes.
    const std::string text = "\u4e2d\u6587 na\u00efve wrold \u00e9t\u00e9";
    const Known known{{"\u4e2d\u6587"}};
    const Ranges found = misspelt_in(text, {CharRange{0, 100}}, SpellRules::Text, known, never);
    EXPECT_EQ(found, (Ranges{CharRange{3, 8}, CharRange{9, 14}, CharRange{15, 18}}));
}

TEST(SpellPiece, ARegionStartingInsideTheTextCountsFromItsStart) {
    const std::string text = "\u00e9\u00e9\u00e9 abc xyz";
    const Known known{{"abc"}};
    const Ranges found = misspelt_in(text, {CharRange{3, 11}}, SpellRules::Text, known, never);
    EXPECT_EQ(found, (Ranges{CharRange{8, 11}}));
}

TEST(SpellPiece, AWordNeverRunsAcrossTwoRegions) {
    std::vector<std::string> asked;
    const Known known{{}, &asked};
    misspelt_in("helloworld", {CharRange{0, 5}, CharRange{5, 10}}, SpellRules::Text, known, never);
    EXPECT_EQ(asked, (std::vector<std::string>{"hello", "world"}));
}

TEST(SpellPiece, TheRulesAreTheOnesGiven) {
    std::vector<std::string> code;
    std::vector<std::string> prose;
    misspelt_in("gtk_widget_show %s", {CharRange{0, 18}}, SpellRules::Code, Known{{}, &code},
                never);
    misspelt_in("gtk_widget_show %s", {CharRange{0, 18}}, SpellRules::Text, Known{{}, &prose},
                never);
    EXPECT_TRUE(code.empty());
    EXPECT_EQ(prose, (std::vector<std::string>{"gtk", "widget", "show", "s"}));
}

TEST(SpellPiece, NoRegionsOrARegionPastTheEndFindNothingMore) {
    const Known known{{}};
    EXPECT_TRUE(misspelt_in("wrold", {}, SpellRules::Text, known, never).empty());
    EXPECT_EQ(misspelt_in("wrold", {CharRange{0, 99}, CharRange{120, 130}}, SpellRules::Text, known,
                          never),
              (Ranges{CharRange{0, 5}}));
}

TEST(SpellPiece, TheStopEndsTheWork) {
    std::string text;
    for (int i = 0; i < 1000; ++i) {
        text += "wrold ";
    }
    int asks = 0;
    const auto stop_at_second = [&asks] { return ++asks > 1; };
    const Ranges some =
        misspelt_in(text, {CharRange{0, text.size()}}, SpellRules::Text, Known{{}}, stop_at_second);
    EXPECT_EQ(some.size(), 256u);
    const Ranges none = misspelt_in(text, {CharRange{0, text.size()}}, SpellRules::Text, Known{{}},
                                    [] { return true; });
    EXPECT_TRUE(none.empty());
}

} // namespace
