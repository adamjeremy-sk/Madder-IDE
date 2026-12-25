// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the start settings of EditorSettings: the window's size, maximized, the start choice.

#include <gtest/gtest.h>

#include <climits>
#include <string>

#include "core/editor_settings.h"
#include "core/settings_file.h"
#include "core/settings_keys.h"
#include "core/start_choice.h"
#include "settings_test_dir.h"

namespace {

using settings_test::SettingsDir;
using vermilion::default_settings;
using vermilion::EditorSettings;
using vermilion::load_settings;
using vermilion::normalise_settings;
using vermilion::SettingsFile;
using vermilion::StartChoice;
using vermilion::store_settings;

class StartSettingsFile : public SettingsDir {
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

TEST(StartSettingsDefaults, TheDocumentedDefaults) {
    const EditorSettings settings = default_settings();
    EXPECT_EQ(settings.start_choice, StartChoice::BlankPage);
    EXPECT_FALSE(settings.start_maximized);
    EXPECT_EQ(settings.window_width, 1100);
    EXPECT_EQ(settings.window_height, 700);
}

TEST(StartSettingsDefaults, TheApprovedNames) {
    namespace names = vermilion::settings;
    EXPECT_EQ(std::string(names::kOnStart), std::string("on_start"));
    EXPECT_EQ(std::string(names::kOnStartDefault), std::string("blank_page"));
    EXPECT_EQ(std::string(names::kWindowGroup), std::string("window"));
    EXPECT_EQ(std::string(names::kStartMaximized), std::string("start_maximized"));
    EXPECT_FALSE(names::kStartMaximizedDefault);
    EXPECT_EQ(std::string(names::kWindowWidth), std::string("width"));
    EXPECT_EQ(names::kWindowWidthDefault, 1100);
    EXPECT_EQ(names::kWindowWidthMin, 640);
    EXPECT_EQ(names::kWindowWidthMax, 7680);
    EXPECT_EQ(std::string(names::kWindowHeight), std::string("height"));
    EXPECT_EQ(names::kWindowHeightDefault, 700);
    EXPECT_EQ(names::kWindowHeightMin, 400);
    EXPECT_EQ(names::kWindowHeightMax, 4320);
}

TEST(StartSettingsDefaults, TheOnStartDefaultIsTheBlankPageWord) {
    EXPECT_EQ(std::string(vermilion::settings::kOnStartDefault),
              std::string(vermilion::start_choice_id(StartChoice::BlankPage)));
}

TEST(StartSettingsDefaults, EqualityLooksAtTheNewFields) {
    const EditorSettings base = default_settings();
    EditorSettings other = base;
    other.start_choice = StartChoice::ReopenTabs;
    EXPECT_TRUE(other != base);
    EXPECT_FALSE(other == base);
    other = base;
    other.start_maximized = true;
    EXPECT_TRUE(other != base);
    other = base;
    other.window_width = 1101;
    EXPECT_TRUE(other != base);
    other = base;
    other.window_height = 701;
    EXPECT_TRUE(other != base);
}

TEST(StartSettingsNormalise, TheWidthStaysBetweenItsBounds) {
    const int cases[][2] = {
        {INT_MIN, 640}, {-1, 640},    {0, 640},     {639, 640},   {640, 640},
        {1100, 1100},   {5000, 5000}, {7680, 7680}, {7681, 7680}, {INT_MAX, 7680},
    };
    for (const auto& pair : cases) {
        EditorSettings settings;
        settings.window_width = pair[0];
        EXPECT_EQ(normalise_settings(settings).window_width, pair[1]) << pair[0];
    }
}

TEST(StartSettingsNormalise, TheHeightStaysBetweenItsBounds) {
    const int cases[][2] = {
        {INT_MIN, 400}, {-1, 400},  {0, 400},     {399, 400},   {400, 400},
        {500, 500},     {700, 700}, {4320, 4320}, {4321, 4320}, {INT_MAX, 4320},
    };
    for (const auto& pair : cases) {
        EditorSettings settings;
        settings.window_height = pair[0];
        EXPECT_EQ(normalise_settings(settings).window_height, pair[1]) << pair[0];
    }
}

TEST(StartSettingsNormalise, TheSidesMoveSeparatelyAndASecondRunChangesNothing) {
    EditorSettings settings;
    settings.window_width = 10;
    settings.window_height = 9000;
    settings.start_maximized = true;
    settings.start_choice = StartChoice::ReopenTabs;
    const EditorSettings once = normalise_settings(settings);
    EXPECT_EQ(once.window_width, 640);
    EXPECT_EQ(once.window_height, 4320);
    EXPECT_TRUE(once.start_maximized);
    EXPECT_EQ(once.start_choice, StartChoice::ReopenTabs);
    EXPECT_TRUE(normalise_settings(once) == once);
}

TEST_F(StartSettingsFile, EveryNewKeyIsRead) {
    put("[window]\nstart_maximized=true\nwidth=1600\nheight=900\n"
        "[files]\non_start=reopen_tabs\n");
    const EditorSettings settings = read_back();
    EXPECT_TRUE(settings.start_maximized);
    EXPECT_EQ(settings.window_width, 1600);
    EXPECT_EQ(settings.window_height, 900);
    EXPECT_EQ(settings.start_choice, StartChoice::ReopenTabs);
}

TEST_F(StartSettingsFile, TheKeysAreReadOnlyFromTheirGroups) {
    put("[files]\nstart_maximized=true\nwidth=1600\nheight=900\n"
        "[window]\non_start=reopen_tabs\n"
        "[appearance]\nstart_maximized=true\nwidth=1600\nheight=900\non_start=reopen_tabs\n");
    EXPECT_TRUE(read_back() == default_settings());
}

TEST_F(StartSettingsFile, SizesOutsideTheBoundsAreMovedIntoThem) {
    put("[window]\nwidth=100\nheight=99999\n");
    EditorSettings settings = read_back();
    EXPECT_EQ(settings.window_width, 640);
    EXPECT_EQ(settings.window_height, 4320);

    put("[window]\nwidth=9000\nheight=-5\n");
    settings = read_back();
    EXPECT_EQ(settings.window_width, 7680);
    EXPECT_EQ(settings.window_height, 400);
}

TEST_F(StartSettingsFile, TextThatIsNotAValueGivesTheDefault) {
    put("[window]\nstart_maximized=maybe\nwidth=abc\nheight=1.5\n"
        "[files]\non_start=blank_window\n");
    EXPECT_TRUE(read_back() == default_settings());

    put("[window]\nwidth=99999999999\nheight=99999999999\n");
    const EditorSettings settings = read_back();
    EXPECT_EQ(settings.window_width, 1100);
    EXPECT_EQ(settings.window_height, 700);
}

TEST_F(StartSettingsFile, TheOnStartWordIgnoresCase) {
    put("[files]\non_start=REOPEN_TABS\n");
    EXPECT_EQ(read_back().start_choice, StartChoice::ReopenTabs);
    put("[files]\non_start=Reopen_Tabs\n");
    EXPECT_EQ(read_back().start_choice, StartChoice::ReopenTabs);
}

TEST_F(StartSettingsFile, AChangedWidthWritesOnlyTheWidth) {
    EditorSettings settings = default_settings();
    settings.window_width = 1600;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[window]"));
    EXPECT_TRUE(contains(written, "width=1600"));
    EXPECT_FALSE(contains(written, "height"));
    EXPECT_FALSE(contains(written, "start_maximized"));
    EXPECT_FALSE(contains(written, "[files]"));
}

TEST_F(StartSettingsFile, AChangedHeightWritesOnlyTheHeight) {
    EditorSettings settings = default_settings();
    settings.window_height = 900;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[window]"));
    EXPECT_TRUE(contains(written, "height=900"));
    EXPECT_FALSE(contains(written, "width"));
    EXPECT_FALSE(contains(written, "start_maximized"));
    EXPECT_FALSE(contains(written, "[files]"));
}

TEST_F(StartSettingsFile, StartMaximizedWritesOnlyItself) {
    EditorSettings settings = default_settings();
    settings.start_maximized = true;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[window]"));
    EXPECT_TRUE(contains(written, "start_maximized=true"));
    EXPECT_FALSE(contains(written, "width"));
    EXPECT_FALSE(contains(written, "height"));
    EXPECT_FALSE(contains(written, "[files]"));
}

TEST_F(StartSettingsFile, AChangedStartChoiceWritesOnlyOnStart) {
    EditorSettings settings = default_settings();
    settings.start_choice = StartChoice::ReopenTabs;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "[files]"));
    EXPECT_TRUE(contains(written, "on_start=reopen_tabs"));
    EXPECT_FALSE(contains(written, "[window]"));
    EXPECT_FALSE(contains(written, "confirm_large_reload"));
    EXPECT_FALSE(contains(written, "long_line_limit"));
}

TEST_F(StartSettingsFile, EveryNewSettingRoundTrips) {
    EditorSettings settings = default_settings();
    settings.start_choice = StartChoice::ReopenTabs;
    settings.start_maximized = true;
    settings.window_width = 1600;
    settings.window_height = 900;
    store(settings);
    EXPECT_TRUE(read_back() == settings);
}

TEST_F(StartSettingsFile, ChangingBackToTheDefaultsIsWrittenOut) {
    put("[window]\nstart_maximized=true\nwidth=1600\nheight=900\n"
        "[files]\non_start=reopen_tabs\n");
    store(default_settings());
    const std::string written = text();
    EXPECT_TRUE(contains(written, "start_maximized=false"));
    EXPECT_TRUE(contains(written, "width=1100"));
    EXPECT_TRUE(contains(written, "height=700"));
    EXPECT_TRUE(contains(written, "on_start=blank_page"));
    EXPECT_TRUE(read_back() == default_settings());
}

TEST_F(StartSettingsFile, SizesAreNormalisedBeforeTheyAreWritten) {
    EditorSettings settings = default_settings();
    settings.window_width = 5;
    settings.window_height = 100000;
    store(settings);
    EXPECT_TRUE(contains(text(), "width=640"));
    EXPECT_TRUE(contains(text(), "height=4320"));
}

TEST_F(StartSettingsFile, AStoreOfTheSameValuesAgainRemembersNothing) {
    put("[window]\nwidth=99999\nheight=12\n[files]\non_start=Reopen_Tabs\n");
    SettingsFile file(path_);
    file.load();
    const std::string before = text();
    store_settings(load_settings(file), file);
    ASSERT_TRUE(file.save().is_ok());
    EXPECT_EQ(text(), before);
}

TEST_F(StartSettingsFile, UnknownKeysOfTheWindowGroupSurvive) {
    put("[window]\nfuture=abc\n[files]\nlater=yes\n");
    EditorSettings settings = default_settings();
    settings.window_width = 1600;
    settings.start_choice = StartChoice::ReopenTabs;
    store(settings);
    const std::string written = text();
    EXPECT_TRUE(contains(written, "future=abc"));
    EXPECT_TRUE(contains(written, "later=yes"));
    EXPECT_TRUE(contains(written, "width=1600"));
    EXPECT_TRUE(contains(written, "on_start=reopen_tabs"));
}

TEST_F(StartSettingsFile, TwoProgramsWritingDifferentKeysKeepBoth) {
    SettingsFile first(path_);
    SettingsFile second(path_);
    first.load();
    second.load();
    EditorSettings a = default_settings();
    a.window_width = 1600;
    EditorSettings b = default_settings();
    b.start_choice = StartChoice::ReopenTabs;
    store_settings(a, first);
    store_settings(b, second);
    ASSERT_TRUE(first.save().is_ok());
    ASSERT_TRUE(second.save().is_ok());
    const EditorSettings result = read_back();
    EXPECT_EQ(result.window_width, 1600);
    EXPECT_EQ(result.start_choice, StartChoice::ReopenTabs);
}

} // namespace
