// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the words that differ between two versions of a line.

#include "core/changed_words.h"

#include <gtest/gtest.h>

#include <random>
#include <string>
#include <string_view>

namespace {

using vermilion::ChangedWords;

ChangedWords changed_words(std::string_view left, std::string_view right) {
    vermilion::MyersWork work;
    return vermilion::changed_words(left, right, work);
}

// The marked parts of an ASCII line, in brackets.
std::string marked(std::string_view line, const std::vector<vermilion::WordSpan>& spans) {
    std::string out;
    std::size_t at = 0;
    for (const vermilion::WordSpan& span : spans) {
        out += line.substr(at, span.begin - at);
        out += "[" + std::string(line.substr(span.begin, span.end - span.begin)) + "]";
        at = span.end;
    }
    return out + std::string(line.substr(at));
}

std::string both(std::string_view left, std::string_view right) {
    const ChangedWords words = changed_words(left, right);
    return marked(left, words.left) + " | " + marked(right, words.right);
}

TEST(ChangedWords, TheWordsThatDifferAreMarkedOnBothSides) {
    EXPECT_EQ(both("port = 8080", "port = 9000"), "port = [8080] | port = [9000]");
    EXPECT_EQ(both("the quick brown fox", "the slow brown dog"),
              "the [quick] brown [fox] | the [slow] brown [dog]");
}

TEST(ChangedWords, AWordOfOneSideOnlyIsMarkedThere) {
    EXPECT_EQ(both("one two three", "one two and three"), "one two three | one two [and ]three");
}

TEST(ChangedWords, MarksWithOnlyBlanksBetweenThemAreOne) {
    EXPECT_EQ(both("keep these old words here", "keep these new terms here"),
              "keep these [old words] here | keep these [new terms] here");
}

TEST(ChangedWords, SignsStandForThemselves) {
    EXPECT_EQ(both("call(first, second);", "call(first; second);"),
              "call(first[,] second); | call(first[;] second);");
}

TEST(ChangedWords, CharactersAreCountedNotBytes) {
    const ChangedWords words =
        changed_words("l'\u00e9t\u00e9 est beau", "l'\u00e9t\u00e9 est chaud");
    ASSERT_EQ(words.left.size(), 1u);
    EXPECT_EQ(words.left[0].begin, 10u);
    EXPECT_EQ(words.left[0].end, 14u);
    ASSERT_EQ(words.right.size(), 1u);
    EXPECT_EQ(words.right[0].end, 15u);
}

TEST(ChangedWords, NothingIsMarkedInEqualLinesOrInDifferentOnes) {
    EXPECT_EQ(both("the same", "the same"), "the same | the same");
    EXPECT_EQ(both("alpha beta gamma", "one two three"), "alpha beta gamma | one two three");
    EXPECT_EQ(both("", "text"), " | text");
    EXPECT_EQ(both("   ", "\t"), "    | \t");
}

TEST(ChangedWords, WhereVeryManyWordsDifferTheyAreNotToldApart) {
    std::string middle_left;
    std::string middle_right;
    for (std::size_t i = 0; i < 2 * vermilion::kMostWordsDiffering; ++i) {
        middle_left += "a" + std::to_string(i) + ",";
        middle_right += (i % 2 == 0 ? "a" : "b") + std::to_string(i) + ",";
    }
    const std::string start(20000, 's');
    const ChangedWords words =
        changed_words(start + ",x" + middle_left + "end", start + ",y" + middle_right + "end");
    ASSERT_EQ(words.left.size(), 1u);
    EXPECT_EQ(words.left[0].begin, 20001u);
}

// The steps are for all the lines of a comparison: hostile ones cannot keep it busy.
TEST(ChangedWords, WithoutStepsLeftOnlyTheEndsAreLeftOut) {
    vermilion::MyersWork work;
    work.limit = 10;
    work.used = 10;
    const std::string left = "a shared start: one two three, and a shared end";
    const std::string right = "a shared start: four two five, and a shared end";
    const ChangedWords words = vermilion::changed_words(left, right, work);
    EXPECT_EQ(marked(left, words.left), "a shared start: [one two three], and a shared end");
    EXPECT_EQ(marked(right, words.right), "a shared start: [four two five], and a shared end");
    EXPECT_EQ(work.used, 10u);
}

// Whatever the lines are, the marks are in order, apart, inside, and what is left of both lines
// without them is the same.
TEST(ChangedWords, WhatIsNotMarkedIsTheSameOnBothSides) {
    std::mt19937 random(20261224);
    const std::string letters = "ab,. (x";
    const auto line = [&] {
        std::string text;
        for (std::size_t i = random() % 14; i > 0; --i) {
            text += letters[random() % letters.size()];
        }
        return text;
    };
    int with_marks = 0;
    for (int i = 0; i < 50000; ++i) {
        const std::string left = line();
        const std::string right = line();
        const ChangedWords words = changed_words(left, right);
        const auto rest = [](const std::string& text, const std::vector<vermilion::WordSpan>& in) {
            std::string out;
            std::size_t at = 0;
            for (const vermilion::WordSpan& span : in) {
                EXPECT_TRUE(span.begin >= at && span.begin < span.end && span.end <= text.size());
                out += text.substr(at, span.begin - at);
                at = span.end;
            }
            return out + text.substr(at);
        };
        if (words.left.empty() && words.right.empty()) {
            continue;
        }
        ++with_marks;
        const auto without_blanks = [](std::string text) {
            std::string out;
            for (const char c : text) {
                out += c == ' ' ? "" : std::string(1, c);
            }
            return out;
        };
        ASSERT_EQ(without_blanks(rest(left, words.left)), without_blanks(rest(right, words.right)))
            << "[" << left << "] [" << right << "]";
    }
    EXPECT_GT(with_marks, 5000);
}

} // namespace
