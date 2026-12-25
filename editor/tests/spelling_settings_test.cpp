// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the spelling settings of EditorSettings: their names, defaults and settings.ini.

#include <gtest/gtest.h>

#include <string>

#include "core/editor_settings.h"
#include "core/settings_file.h"
#include "core/settings_keys.h"
#include "settings_test_dir.h"

namespace {

using settings_test::SettingsDir;
using vermilion::default_settings;
using vermilion::EditorSettings;
using vermilion::load_settings;
using vermilion::normalise_settings;
using vermilion::SettingsFile;
using vermilion::store_settings;

class SpellingSettingsFile : public SettingsDir {
protected:
    EditorSettings read_back() const {
        SettingsFile reader(path_);
        reader.load();
        return load_settings(reader);
    }

    void store(const EditorSettings& settings) const {
        SettingsFile file(path_);
        file.load();
        store_settings(settings, file);
        ASSERT_TRUE(file.save().is_ok());
    }
};

TEST(SpellingSettingsDefaults, OffWithTheSystemsLanguageAndBothLists) {
    const EditorSettings settings = default_settings();
    EXPECT_FALSE(settings.check_spelling);
    EXPECT_EQ(settings.spelling_language, std::string());
    EXPECT_TRUE(settings.spelling_vermilion_words);
    EXPECT_TRUE(settings.spelling_personal_words);
}

TEST(SpellingSettingsDefaults, TheApprovedNames) {
    namespace names = vermilion::settings;
    EXPECT_EQ(std::string(names::kCheckSpelling), std::string("check_spelling"));
    EXPECT_FALSE(names::kCheckSpellingDefault);
    EXPECT_EQ(std::string(names::kSpellingLanguage), std::string("spelling_language"));
    EXPECT_EQ(std::string(names::kSpellingLanguageDefault), std::string());
    EXPECT_EQ(std::string(names::kSpellingVermilionWords), std::string("spelling_vermilion_words"));
    EXPECT_TRUE(names::kSpellingVermilionWordsDefault);
    EXPECT_EQ(std::string(names::kSpellingPersonalWords), std::string("spelling_personal_words"));
    EXPECT_TRUE(names::kSpellingPersonalWordsDefault);
}

TEST(SpellingSettingsDefaults, EqualityLooksAtEachField) {
    const EditorSettings base = default_settings();
    EditorSettings other = base;
    other.check_spelling = true;
    EXPECT_FALSE(other == base);
    other = base;
    other.spelling_language = "en_GB";
    EXPECT_FALSE(other == base);
    other = base;
    other.spelling_vermilion_words = false;
    EXPECT_FALSE(other == base);
    other = base;
    other.spelling_personal_words = false;
    EXPECT_FALSE(other == base);
}

TEST(SpellingSettingsNormalise, BlanksAroundTheLanguageAreCut) {
    EditorSettings settings = default_settings();
    settings.spelling_language = " \ten_GB\t ";
    EXPECT_EQ(normalise_settings(settings).spelling_language, std::string("en_GB"));
    settings.check_spelling = true;
    settings.spelling_vermilion_words = false;
    settings.spelling_personal_words = false;
    const EditorSettings clean = normalise_settings(settings);
    EXPECT_TRUE(clean.check_spelling);
    EXPECT_FALSE(clean.spelling_vermilion_words);
    EXPECT_FALSE(clean.spelling_personal_words);
}

TEST_F(SpellingSettingsFile, TheKeysAreReadFromTheEditorGroup) {
    put("[editor]\ncheck_spelling=true\nspelling_language= fr_FR \n"
        "spelling_vermilion_words=false\nspelling_personal_words=false\n");
    const EditorSettings settings = read_back();
    EXPECT_TRUE(settings.check_spelling);
    EXPECT_EQ(settings.spelling_language, std::string("fr_FR"));
    EXPECT_FALSE(settings.spelling_vermilion_words);
    EXPECT_FALSE(settings.spelling_personal_words);
}

TEST_F(SpellingSettingsFile, OtherGroupsAndValuesOfTheWrongTypeGiveTheDefaults) {
    put("[files]\ncheck_spelling=true\nspelling_language=fr_FR\n"
        "[editor]\nspelling_vermilion_words=no\nspelling_personal_words=2\n");
    EXPECT_TRUE(read_back() == default_settings());
}

TEST_F(SpellingSettingsFile, ACheckedBoxWritesOnlyItsKey) {
    EditorSettings settings = default_settings();
    settings.check_spelling = true;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[editor]"));
    EXPECT_TRUE(contains(written, "check_spelling=true"));
    EXPECT_FALSE(contains(written, "spelling_language"));
    EXPECT_FALSE(contains(written, "spelling_vermilion_words"));
    EXPECT_FALSE(contains(written, "spelling_personal_words"));
}

TEST_F(SpellingSettingsFile, EverySettingRoundTripsAndComesBackToTheDefault) {
    EditorSettings settings = default_settings();
    settings.check_spelling = true;
    settings.spelling_language = "en_GB";
    settings.spelling_vermilion_words = false;
    settings.spelling_personal_words = false;
    store(settings);
    EXPECT_TRUE(read_back() == settings);
    store(default_settings());
    const std::string written = text();
    EXPECT_TRUE(contains(written, "check_spelling=false"));
    EXPECT_TRUE(contains(written, "spelling_language=\n"));
    EXPECT_TRUE(contains(written, "spelling_vermilion_words=true"));
    EXPECT_TRUE(contains(written, "spelling_personal_words=true"));
    EXPECT_TRUE(read_back() == default_settings());
}

} // namespace
