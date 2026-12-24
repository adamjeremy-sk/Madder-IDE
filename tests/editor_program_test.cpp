// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the rules that tell the light editor and the IDE apart (core/editor_program.h).

#include <gtest/gtest.h>

#include <string>

#include "core/editor_program.h"
#include "core/recovery_store.h"
#include "core/start_choice.h"

namespace {

using vermilion::default_option_refusal;
using vermilion::has_start_setting;
using vermilion::keeps_last_tabs;
using vermilion::program_command;
using vermilion::program_name;
using vermilion::RecoveryProgram;
using vermilion::reopens_last_tabs;
using vermilion::StartChoice;
using vermilion::starts_with_blank_page;
using vermilion::takes_default_options;

TEST(EditorProgram, EachProgramHasItsName) {
    EXPECT_STREQ(program_name(RecoveryProgram::Light), "Vermilion Editor");
    EXPECT_STREQ(program_name(RecoveryProgram::Ide), "Vermilion IDE");
}

TEST(EditorProgram, EachProgramHasItsCommand) {
    EXPECT_STREQ(program_command(RecoveryProgram::Light), "vermilion");
    EXPECT_STREQ(program_command(RecoveryProgram::Ide), "vermilion-ide");
}

TEST(EditorProgram, OnlyTheLightEditorStartsWithABlankPage) {
    EXPECT_TRUE(starts_with_blank_page(RecoveryProgram::Light));
    EXPECT_FALSE(starts_with_blank_page(RecoveryProgram::Ide));
}

TEST(EditorProgram, TheLightEditorReopensOnAPlainStartWhenSettingsAskForIt) {
    EXPECT_TRUE(reopens_last_tabs(RecoveryProgram::Light, StartChoice::ReopenTabs, true));
    EXPECT_FALSE(reopens_last_tabs(RecoveryProgram::Light, StartChoice::ReopenTabs, false));
    EXPECT_FALSE(reopens_last_tabs(RecoveryProgram::Light, StartChoice::BlankPage, true));
    EXPECT_FALSE(reopens_last_tabs(RecoveryProgram::Light, StartChoice::BlankPage, false));
}

TEST(EditorProgram, TheIdeNeverReopensTheLastTabs) {
    EXPECT_FALSE(reopens_last_tabs(RecoveryProgram::Ide, StartChoice::ReopenTabs, true));
    EXPECT_FALSE(reopens_last_tabs(RecoveryProgram::Ide, StartChoice::ReopenTabs, false));
    EXPECT_FALSE(reopens_last_tabs(RecoveryProgram::Ide, StartChoice::BlankPage, true));
    EXPECT_FALSE(reopens_last_tabs(RecoveryProgram::Ide, StartChoice::BlankPage, false));
}

TEST(EditorProgram, OnlyTheLightEditorKeepsItsTabsAtAQuit) {
    EXPECT_TRUE(keeps_last_tabs(RecoveryProgram::Light));
    EXPECT_FALSE(keeps_last_tabs(RecoveryProgram::Ide));
}

TEST(EditorProgram, OnlyTheLightEditorHasTheStartSetting) {
    EXPECT_TRUE(has_start_setting(RecoveryProgram::Light));
    EXPECT_FALSE(has_start_setting(RecoveryProgram::Ide));
}

TEST(EditorProgram, OnlyTheLightEditorTakesTheDefaultProgramOptions) {
    EXPECT_TRUE(takes_default_options(RecoveryProgram::Light));
    EXPECT_FALSE(takes_default_options(RecoveryProgram::Ide));
}

TEST(EditorProgram, TheIdeRefusesEachDefaultProgramOptionWithOneLine) {
    EXPECT_EQ(default_option_refusal(RecoveryProgram::Ide, "--make-default"),
              "vermilion-ide has no --make-default: run vermilion --make-default instead.\n");
    EXPECT_EQ(default_option_refusal(RecoveryProgram::Ide, "--revert-default"),
              "vermilion-ide has no --revert-default: run vermilion --revert-default instead.\n");
}

} // namespace
