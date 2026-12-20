// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the spelling language: what a language tag may be.

#include <gtest/gtest.h>

#include <string>

#include "core/spell_language.h"

namespace {

using vermilion::is_language_tag;

TEST(SpellLanguageTag, LettersDigitsAndUnderscoresStartingWithALetter) {
    EXPECT_TRUE(is_language_tag("en"));
    EXPECT_TRUE(is_language_tag("en_GB"));
    EXPECT_TRUE(is_language_tag("de_DE_frami"));
    EXPECT_TRUE(is_language_tag("sr_Latn"));
    EXPECT_TRUE(is_language_tag("x9"));
    EXPECT_TRUE(is_language_tag(std::string(32, 'a')));
    EXPECT_FALSE(is_language_tag(std::string(33, 'a')));
    EXPECT_FALSE(is_language_tag(""));
    EXPECT_FALSE(is_language_tag("e"));
    EXPECT_FALSE(is_language_tag("1en"));
    EXPECT_FALSE(is_language_tag("_en"));
    EXPECT_FALSE(is_language_tag("en-GB"));
    EXPECT_FALSE(is_language_tag("en_GB.UTF-8"));
    EXPECT_FALSE(is_language_tag("en_GB@euro"));
    EXPECT_FALSE(is_language_tag("../x"));
    EXPECT_FALSE(is_language_tag("en GB"));
    EXPECT_FALSE(is_language_tag("\xc3\xa9n"));
}

} // namespace
