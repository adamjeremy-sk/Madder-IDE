// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The program's texts before a language is chosen, and the names in braces.

#include "core/translate.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <string>

namespace vermilion {
namespace {

TEST(TranslateTest, EveryTextIsEnglishUntilTheTranslationsStart) {
    EXPECT_STREQ(tr("_Save"), "_Save");
    EXPECT_STREQ(tr_in("a tab", "Close"), "Close");
    EXPECT_STREQ(tr_later("_Open"), "_Open");
    EXPECT_FALSE(translated());
}

TEST(TranslateTest, OneThingHasAFormOfItsOwn) {
    EXPECT_STREQ(tr_count("one", "many", 0), "many");
    EXPECT_STREQ(tr_count("one", "many", 1), "one");
    EXPECT_STREQ(tr_count("one", "many", 2), "many");
    EXPECT_STREQ(tr_count("one", "many", UINT64_MAX), "many");
}

TEST(FillTest, NamesAreReplacedWhereverTheyStand) {
    EXPECT_EQ(fill("{a} and {b}, then {a}", {{"a", "1"}, {"b", "2"}}), "1 and 2, then 1");
    EXPECT_EQ(fill("{b}{a}", {{"a", "1"}, {"b", "2"}}), "21");
    EXPECT_EQ(fill("nothing to fill", {{"a", "1"}}), "nothing to fill");
    EXPECT_EQ(fill("", {{"a", "1"}}), "");
    EXPECT_EQ(fill("-{a}-", {{"a", ""}}), "--");
}

TEST(FillTest, ANameThatIsNotKnownStays) {
    EXPECT_EQ(fill("{title} {b}", {{"b", "2"}}), "{title} 2");
    EXPECT_EQ(fill("{A} {a } {}", {{"a", "1"}}), "{A} {a } {}");
}

// A regular expression in a message may hold braces of its own.
TEST(FillTest, LooseBracesAreText) {
    EXPECT_EQ(fill("a{2,} {a}", {{"a", "1"}}), "a{2,} 1");
    EXPECT_EQ(fill("{{a}}", {{"a", "1"}}), "{1}");
    EXPECT_EQ(fill("} {a} {", {{"a", "1"}}), "} 1 {");
    EXPECT_EQ(fill("{a", {{"a", "1"}}), "{a");
}

// The title of a document is a person's own text: "{path}" in it stays what it is.
TEST(FillTest, WhatIsFilledInIsNotLookedAtAgain) {
    EXPECT_EQ(fill("{title}: {path}", {{"title", "{path}"}, {"path", "{title}"}}),
              "{path}: {title}");
    EXPECT_EQ(fill("{a}b}", {{"a", "{"}, {"b", "wrong"}}), "{b}");
}

TEST(FillTest, ANulByteInAValueIsKept) {
    EXPECT_EQ(fill("[{a}]", {{"a", std::string("x\0y", 3)}}), std::string("[x\0y]", 5));
}

} // namespace
} // namespace vermilion
