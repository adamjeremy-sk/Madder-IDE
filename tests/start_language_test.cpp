// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Where the translations are looked for, and the language of settings.ini before GTK starts.

#include "ui/start_language.h"

#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>

#include "core/settings_file.h"
#include "core/translate.h"
#include "settings_test_dir.h"

namespace vermilion::ui {
namespace {

using StartLanguageTest = settings_test::SettingsDir;

TEST_F(StartLanguageTest, TheFolderBesideTheProgramIsTaken) {
    std::error_code ec;
    std::filesystem::create_directories(root_ + "/opt/bin", ec);
    const std::string program = root_ + "/opt/bin/vermilion";
    EXPECT_NE(translations_folder(program), root_ + "/opt/share/locale") << "there is none yet";
    EXPECT_FALSE(translations_folder(program).empty());
    EXPECT_FALSE(translations_folder("").empty()); // the program's own path is not known
    std::filesystem::create_directories(root_ + "/opt/share/locale", ec);
    EXPECT_EQ(translations_folder(program), root_ + "/opt/share/locale");
}

// GLib reads the person's folders once, so this program has one test of the settings only.
TEST_F(StartLanguageTest, TheLanguageOfTheSettingsIsStarted) {
    setenv("XDG_CONFIG_HOME", root_.c_str(), 1);
    unsetenv("LANGUAGE");
    if (SettingsFile::default_path() != path_) {
        GTEST_SKIP() << "the settings are at " << SettingsFile::default_path();
    }
    start_language();
    EXPECT_EQ(std::getenv("LANGUAGE"), nullptr) << "with no choice the system decides";
    put("[appearance]\nlanguage=pt_BR\n");
    start_language();
    ASSERT_NE(std::getenv("LANGUAGE"), nullptr);
    EXPECT_STREQ(std::getenv("LANGUAGE"), "pt_BR");
    EXPECT_STREQ(tr("no translation is installed for this"),
                 "no translation is installed for this");
}

} // namespace
} // namespace vermilion::ui
