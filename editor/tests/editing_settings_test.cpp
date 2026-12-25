// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the editing settings of EditorSettings and EditorLook: auto-indent and bracket shading.

#include <gtest/gtest.h>

#include <string>

#include "core/editor_look.h"
#include "core/editor_settings.h"
#include "core/settings_file.h"
#include "core/settings_keys.h"
#include "settings_test_dir.h"

namespace {

using settings_test::SettingsDir;
using vermilion::default_settings;
using vermilion::EditorLook;
using vermilion::EditorSettings;
using vermilion::load_settings;
using vermilion::make_look;
using vermilion::normalise_settings;
using vermilion::SettingsFile;
using vermilion::store_settings;

class EditingSettingsFile : public SettingsDir {
protected:
    // Reads the settings file from disk with a fresh SettingsFile.
    EditorSettings read_back() const {
        SettingsFile reader(path_);
        reader.load();
        return load_settings(reader);
    }

    // Stores `settings` over the file on disk and saves it.
    void store(const EditorSettings& settings) const {
        SettingsFile file(path_);
        file.load();
        store_settings(settings, file);
        ASSERT_TRUE(file.save().is_ok());
    }
};

TEST(EditingSettingsDefaults, AutoIndentIsOnAndBracketShadingIsOff) {
    const EditorSettings settings = default_settings();
    EXPECT_TRUE(settings.auto_indent);
    EXPECT_FALSE(settings.highlight_matching_brackets);
}

TEST(EditingSettingsDefaults, TypewriterModeIsOffAndSoIsItsClick) {
    namespace names = vermilion::settings;
    const EditorSettings settings = default_settings();
    EXPECT_FALSE(settings.typewriter_mode);
    EXPECT_FALSE(settings.typewriter_click);
    EXPECT_EQ(std::string(names::kTypewriterMode), std::string("typewriter_mode"));
    EXPECT_EQ(std::string(names::kTypewriterClick), std::string("typewriter_click"));
    EditorSettings other = settings;
    other.typewriter_mode = true;
    EXPECT_TRUE(other != settings);
    other = settings;
    other.typewriter_click = true;
    EXPECT_TRUE(other != settings);
}

TEST(EditingSettingsDefaults, TheApprovedNames) {
    namespace names = vermilion::settings;
    EXPECT_EQ(std::string(names::kEditorGroup), std::string("editor"));
    EXPECT_EQ(std::string(names::kAutoIndent), std::string("auto_indent"));
    EXPECT_TRUE(names::kAutoIndentDefault);
    EXPECT_EQ(std::string(names::kHighlightMatchingBrackets),
              std::string("highlight_matching_brackets"));
    EXPECT_FALSE(names::kHighlightMatchingBracketsDefault);
}

TEST(EditingSettingsDefaults, EqualityLooksAtBothFields) {
    const EditorSettings base = default_settings();
    EditorSettings other = base;
    other.auto_indent = false;
    EXPECT_TRUE(other != base);
    EXPECT_FALSE(other == base);
    other = base;
    other.highlight_matching_brackets = true;
    EXPECT_TRUE(other != base);
    EXPECT_FALSE(other == base);
}

TEST(EditingSettingsNormalise, BothFieldsAreKept) {
    EditorSettings settings = default_settings();
    settings.auto_indent = false;
    settings.highlight_matching_brackets = true;
    const EditorSettings once = normalise_settings(settings);
    EXPECT_FALSE(once.auto_indent);
    EXPECT_TRUE(once.highlight_matching_brackets);
    EXPECT_TRUE(normalise_settings(once) == once);
}

TEST(EditingLook, TheDefaultsAreTheSettingsDefaults) {
    const EditorLook look;
    EXPECT_TRUE(look.auto_indent);
    EXPECT_FALSE(look.highlight_matching_brackets);
    EXPECT_TRUE(look == make_look(default_settings(), false));
}

TEST(EditingLook, EqualityLooksAtBothFields) {
    const EditorLook base;
    EditorLook other = base;
    other.auto_indent = false;
    EXPECT_TRUE(other != base);
    EXPECT_FALSE(other == base);
    other = base;
    other.highlight_matching_brackets = true;
    EXPECT_TRUE(other != base);
    EXPECT_FALSE(other == base);
}

TEST(EditingLook, TypewriterModeAndItsClickReachTheLook) {
    EditorSettings values = default_settings();
    const EditorLook off = make_look(values, false);
    EXPECT_FALSE(off.typewriter_mode);
    EXPECT_FALSE(off.typewriter_click);
    values.typewriter_mode = true;
    const EditorLook on = make_look(values, false);
    EXPECT_TRUE(on.typewriter_mode);
    EXPECT_FALSE(on.typewriter_click);
    EXPECT_TRUE(on != off);
    values.typewriter_click = true;
    EXPECT_TRUE(make_look(values, false).typewriter_click);
    EXPECT_TRUE(make_look(values, false) != on);
}

TEST(EditingLook, TheLookTakesEachFieldFromTheSettings) {
    EditorSettings values = default_settings();
    values.auto_indent = false;
    EditorLook look = make_look(values, true);
    EXPECT_FALSE(look.auto_indent);
    EXPECT_FALSE(look.highlight_matching_brackets);
    values = default_settings();
    values.highlight_matching_brackets = true;
    look = make_look(values, false);
    EXPECT_TRUE(look.auto_indent);
    EXPECT_TRUE(look.highlight_matching_brackets);
}

TEST_F(EditingSettingsFile, BothKeysAreRead) {
    put("[editor]\nauto_indent=false\nhighlight_matching_brackets=true\n");
    const EditorSettings settings = read_back();
    EXPECT_FALSE(settings.auto_indent);
    EXPECT_TRUE(settings.highlight_matching_brackets);
    put("[editor]\nauto_indent=true\nhighlight_matching_brackets=false\n");
    EXPECT_TRUE(read_back() == default_settings());
}

TEST_F(EditingSettingsFile, TheKeysAreReadOnlyFromTheEditorGroup) {
    put("[appearance]\nauto_indent=false\nhighlight_matching_brackets=true\n"
        "[files]\nauto_indent=false\nhighlight_matching_brackets=true\n");
    EXPECT_TRUE(read_back() == default_settings());
}

TEST_F(EditingSettingsFile, TextThatIsNotABooleanGivesTheDefault) {
    put("[editor]\nauto_indent=off\nhighlight_matching_brackets=yes\n");
    EXPECT_TRUE(read_back() == default_settings());
}

TEST_F(EditingSettingsFile, AutoIndentOffWritesOnlyItself) {
    EditorSettings settings = default_settings();
    settings.auto_indent = false;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[editor]"));
    EXPECT_TRUE(contains(written, "auto_indent=false"));
    EXPECT_FALSE(contains(written, "highlight_matching_brackets"));
    EXPECT_FALSE(contains(written, "tab_width"));
    EXPECT_FALSE(contains(written, "[appearance]"));
}

TEST_F(EditingSettingsFile, TypewriterModeAndItsClickAreKeptApart) {
    EditorSettings settings = default_settings();
    settings.typewriter_mode = true;
    store(settings);
    EXPECT_TRUE(contains(text(), "typewriter_mode=true"));
    EXPECT_FALSE(contains(text(), "typewriter_click"));
    EXPECT_TRUE(read_back() == settings);
    settings.typewriter_mode = false;
    settings.typewriter_click = true;
    store(settings);
    EXPECT_TRUE(contains(text(), "typewriter_mode=false"));
    EXPECT_TRUE(contains(text(), "typewriter_click=true"));
    EXPECT_TRUE(read_back() == settings);
}

TEST_F(EditingSettingsFile, BracketShadingOnWritesOnlyItself) {
    EditorSettings settings = default_settings();
    settings.highlight_matching_brackets = true;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[editor]"));
    EXPECT_TRUE(contains(written, "highlight_matching_brackets=true"));
    EXPECT_FALSE(contains(written, "auto_indent"));
    EXPECT_FALSE(contains(written, "tab_width"));
    EXPECT_FALSE(contains(written, "[appearance]"));
}

TEST_F(EditingSettingsFile, BothSettingsRoundTrip) {
    EditorSettings settings = default_settings();
    settings.auto_indent = false;
    settings.highlight_matching_brackets = true;
    store(settings);
    EXPECT_TRUE(read_back() == settings);
}

TEST_F(EditingSettingsFile, ChangingBackToTheDefaultsIsWrittenOut) {
    put("[editor]\nauto_indent=false\nhighlight_matching_brackets=true\n");
    store(default_settings());
    const std::string written = text();
    EXPECT_TRUE(contains(written, "auto_indent=true"));
    EXPECT_TRUE(contains(written, "highlight_matching_brackets=false"));
    EXPECT_TRUE(read_back() == default_settings());
}

TEST_F(EditingSettingsFile, AStoreOfTheSameValuesAgainRemembersNothing) {
    put("[editor]\nauto_indent=false\nhighlight_matching_brackets=true\ntab_width=8\n");
    SettingsFile file(path_);
    file.load();
    const std::string before = text();
    store_settings(load_settings(file), file);
    ASSERT_TRUE(file.save().is_ok());
    EXPECT_EQ(text(), before);
}

TEST_F(EditingSettingsFile, TheOtherEditorKeysAndUnknownKeysSurvive) {
    put("[editor]\nfont=Mono 10\ntab_width=8\nfuture=abc\n");
    EditorSettings settings = read_back();
    settings.auto_indent = false;
    settings.highlight_matching_brackets = true;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "font=Mono 10"));
    EXPECT_TRUE(contains(written, "tab_width=8"));
    EXPECT_TRUE(contains(written, "future=abc"));
    EXPECT_TRUE(contains(written, "auto_indent=false"));
    EXPECT_TRUE(contains(written, "highlight_matching_brackets=true"));
}

TEST_F(EditingSettingsFile, TwoProgramsWritingDifferentKeysKeepBoth) {
    SettingsFile first(path_);
    SettingsFile second(path_);
    first.load();
    second.load();
    EditorSettings a = default_settings();
    a.auto_indent = false;
    EditorSettings b = default_settings();
    b.highlight_matching_brackets = true;
    store_settings(a, first);
    store_settings(b, second);
    ASSERT_TRUE(first.save().is_ok());
    ASSERT_TRUE(second.save().is_ok());
    const EditorSettings result = read_back();
    EXPECT_FALSE(result.auto_indent);
    EXPECT_TRUE(result.highlight_matching_brackets);
}

} // namespace
