// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for what a program built on the editor says of itself (core/editor_program.h): the values
// of Vermilion Editor, which name where people's files are, and those of another program. ctest
// runs each test in a process of its own, so the first one sees no other program named.

#include <glib.h>
#include <gtest/gtest.h>

#include <string>

#include "core/editor_program.h"
#include "core/last_tabs.h"
#include "core/recovery_store.h"
#include "core/settings_file.h"
#include "core/spell_word_list.h"
#include "core/start_choice.h"
#include "core/version.h"

namespace {

using vermilion::default_option_refusal;
using vermilion::EditorProgram;
using vermilion::program;
using vermilion::reopens_tabs;
using vermilion::set_program;
using vermilion::StartChoice;

EditorProgram other() {
    EditorProgram made;
    made.name = "Other Editor";
    made.command = "other-editor";
    made.folder = "other";
    made.group = "main";
    made.keeps_tabs = false;
    return made;
}

// People's settings, tabs and recovery copies lie under these names: they never change.
TEST(EditorProgramTest, WithNoneNamedItIsVermilionEditorWithItsFoldersAsEver) {
    EXPECT_EQ(program().name, "Vermilion Editor");
    EXPECT_EQ(program().short_name, "Vermilion");
    EXPECT_EQ(program().command, "vermilion");
    EXPECT_EQ(vermilion::program_version(), vermilion::version());
    EXPECT_EQ(program().folder, "vermilion");
    EXPECT_EQ(program().group, "light");
    EXPECT_TRUE(program().starts_with_blank_page);
    EXPECT_TRUE(program().keeps_tabs);
    EXPECT_TRUE(program().takes_default_options);
    const std::string config = g_get_user_config_dir();
    const std::string state = g_get_user_state_dir();
    EXPECT_EQ(vermilion::SettingsFile::default_path(), config + "/vermilion/settings.ini");
    EXPECT_EQ(vermilion::word_list_path(), config + "/vermilion/" + vermilion::kWordListFileName);
    EXPECT_EQ(vermilion::default_state_path(), state + "/vermilion/state.ini");
    EXPECT_EQ(vermilion::default_recovery_root(), state + "/vermilion/recovery");
}

TEST(EditorProgramTest, AnotherProgramHasFoldersOfItsOwn) {
    set_program(other());
    EXPECT_EQ(program().name, "Other Editor");
    const std::string config = g_get_user_config_dir();
    const std::string state = g_get_user_state_dir();
    EXPECT_EQ(vermilion::SettingsFile::default_path(), config + "/other/settings.ini");
    EXPECT_EQ(vermilion::word_list_path(), config + "/other/" + vermilion::kWordListFileName);
    EXPECT_EQ(vermilion::default_state_path(), state + "/other/state.ini");
    EXPECT_EQ(vermilion::default_recovery_root(), state + "/other/recovery");
}

TEST(EditorProgramTest, AnotherProgramHasAVersionOfItsOwn) {
    EditorProgram made = other();
    made.version = "7.8.9";
    set_program(made);
    EXPECT_EQ(vermilion::program_version(), "7.8.9");
    EXPECT_EQ(vermilion::version_line(program().name), "Other Editor 7.8.9");
}

TEST(EditorProgramTest, TabsReopenOnAPlainStartWhenSettingsAskForIt) {
    const EditorProgram vermilion;
    EXPECT_TRUE(reopens_tabs(vermilion, StartChoice::ReopenTabs, true));
    EXPECT_FALSE(reopens_tabs(vermilion, StartChoice::ReopenTabs, false));
    EXPECT_FALSE(reopens_tabs(vermilion, StartChoice::BlankPage, true));
    EXPECT_FALSE(reopens_tabs(vermilion, StartChoice::BlankPage, false));
}

TEST(EditorProgramTest, AProgramThatKeepsNoTabsReopensNone) {
    EXPECT_FALSE(reopens_tabs(other(), StartChoice::ReopenTabs, true));
    EXPECT_FALSE(reopens_tabs(other(), StartChoice::ReopenTabs, false));
}

TEST(EditorProgramTest, AnOptionIsRefusedInOneLineWithTheProgramsCommand) {
    EXPECT_EQ(default_option_refusal(other(), "--make-default"),
              "other-editor has no --make-default.\n");
    EXPECT_EQ(default_option_refusal(other(), "--revert-default"),
              "other-editor has no --revert-default.\n");
}

} // namespace
