// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the spelling language: what a language tag may be.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "core/spell_language.h"

namespace {

using vermilion::choose_document_language;
using vermilion::choose_spell_language;
using vermilion::is_language_tag;
using vermilion::locale_language;

using Tags = std::vector<std::string>;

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

TEST(SpellLanguageLocale, TheCodesetAndModifierAreLeftOut) {
    EXPECT_EQ(locale_language("en_GB.UTF-8@euro"), "en_GB");
    EXPECT_EQ(locale_language("de_DE@euro"), "de_DE");
    EXPECT_EQ(locale_language("fr.UTF-8"), "fr");
    EXPECT_EQ(locale_language("en"), "en");
    EXPECT_EQ(locale_language("C"), "");
    EXPECT_EQ(locale_language("C.UTF-8"), "");
    EXPECT_EQ(locale_language("POSIX"), "");
    EXPECT_EQ(locale_language(""), "");
    EXPECT_EQ(locale_language("en-GB"), "");
}

TEST(SpellLanguageChoice, AnInstalledWantedLanguageComesFirst) {
    const Tags installed{"de_DE", "en_GB", "en_US"};
    EXPECT_EQ(choose_spell_language("en_GB", {"de_DE.UTF-8"}, installed), "en_GB");
    EXPECT_EQ(choose_spell_language("fr_FR", {"de_DE.UTF-8"}, installed), "de_DE");
    EXPECT_EQ(choose_spell_language("", {"de_DE.UTF-8"}, installed), "de_DE");
}

TEST(SpellLanguageChoice, TheSystemsLocalesInTheirOrder) {
    const Tags installed{"de_DE", "en_GB", "en_US"};
    EXPECT_EQ(choose_spell_language("", {"en_US.UTF-8", "en_US", "en", "C"}, installed), "en_US");
    EXPECT_EQ(choose_spell_language("", {"fr_FR.UTF-8", "fr", "en_GB", "C"}, installed), "en_GB");
    // No exact match: the first dictionary of the language of the first locale that has one.
    EXPECT_EQ(choose_spell_language("", {"en_CA.UTF-8", "en_CA", "en", "C"}, installed), "en_GB");
    EXPECT_EQ(choose_spell_language("", {"pt_BR", "de_AT.UTF-8"}, installed), "de_DE");
    EXPECT_EQ(choose_spell_language("", {"en"}, Tags{"en"}), "en");
}

TEST(SpellLanguageChoice, OtherwiseTheFirstInstalledOrNone) {
    EXPECT_EQ(choose_spell_language("", {"ja_JP.UTF-8", "C"}, Tags{"en_GB", "en_US"}), "en_GB");
    EXPECT_EQ(choose_spell_language("", {}, Tags{"en_US"}), "en_US");
    EXPECT_EQ(choose_spell_language("en_US", {"en_US"}, Tags{}), "");
    // "e" of "e_X" is no language, and "enx" is not of the language "en".
    EXPECT_EQ(choose_spell_language("", {"en_CA"}, Tags{"aa", "enx"}), "aa");
}

TEST(SpellLanguageChoice, ADocumentsOwnInstalledLanguageComesFirst) {
    const Tags installed{"de_DE", "en_GB", "en_US"};
    EXPECT_EQ(choose_document_language("de_DE", "en_GB", {"en_US"}, installed), "de_DE");
    EXPECT_EQ(choose_document_language("fr_FR", "en_GB", {"en_US"}, installed), "en_GB");
    EXPECT_EQ(choose_document_language("", "", {"en_US"}, installed), "en_US");
    EXPECT_EQ(choose_document_language("", "", {"en_US"}, Tags{}), "");
}

} // namespace
