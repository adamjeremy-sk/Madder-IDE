// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the rules that tell the light editor and the IDE apart (core/editor_program.h).

#include <gtest/gtest.h>

#include <sys/stat.h>

#include <optional>
#include <string>
#include <system_error>

#include "core/editor_program.h"
#include "core/recovery_store.h"
#include "core/start_choice.h"
#include "open_test_dir.h"

namespace {

using vermilion::default_option_refusal;
using vermilion::encrypted_file_action;
using vermilion::EncryptedFileAction;
using vermilion::find_ide;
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

TEST(EditorProgram, TheLightEditorHandsAnEncryptedFileOverAndTheIdeRefusesIt) {
    EXPECT_EQ(encrypted_file_action(RecoveryProgram::Light), EncryptedFileAction::HandOver);
    EXPECT_EQ(encrypted_file_action(RecoveryProgram::Ide), EncryptedFileAction::Refuse);
    EXPECT_FALSE(vermilion::takes_handed_over_files(RecoveryProgram::Light));
    EXPECT_TRUE(vermilion::takes_handed_over_files(RecoveryProgram::Ide));
}

// Folders that hold no IDE (empty, a folder named like it, a file that cannot run), then two
// that do: the first is found. Relative and empty elements of PATH are never searched (L10).
class FindIde : public open_test::OpenTestDir {
protected:
    std::string ide_in(const std::string& folder, mode_t mode) {
        make_dir(folder);
        const std::string ide = make_file(folder + "/vermilion-ide");
        ::chmod(ide.c_str(), mode);
        return ide;
    }
};

TEST_F(FindIde, TheFirstAbsoluteFolderWithTheProgramGivesIt) {
    make_dir("empty");
    make_dir("folder");
    make_dir("folder/vermilion-ide");
    ide_in("plain", 0644);
    const std::string first = ide_in("first", 0755);
    ide_in("second", 0755);
    const std::string folders = path_of("empty") + ":" + path_of("folder") + ":" +
                                path_of("plain") + "::" + path_of("first") + ":" +
                                path_of("second");
    EXPECT_EQ(find_ide(folders), std::optional<std::string>(first));
    EXPECT_EQ(find_ide(path_of("empty")), std::nullopt);
    EXPECT_EQ(find_ide(""), std::nullopt);
}

TEST_F(FindIde, AFolderNamedRelativelyIsNeverSearched) {
    ide_in("here", 0755);
    std::error_code error;
    const open_test::fs::path before = open_test::fs::current_path(error);
    open_test::fs::current_path(path_of("here"), error);
    ASSERT_FALSE(error);
    for (const char* search : {"", ".", "./", ":", "../here"}) {
        EXPECT_EQ(find_ide(search), std::nullopt) << search;
    }
    open_test::fs::current_path(before, error);
}

} // namespace
