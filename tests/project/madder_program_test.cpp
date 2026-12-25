// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of what Madder says of itself to the editor, and that the IDE and its guard meet in the
// same files. This file also names Madder as the program that runs, before any test of its test
// program, as main() does in the IDE and in the guard.

#include "project/madder_program.h"

#include <glib.h>
#include <gtest/gtest.h>

#include <string>

#include "core/last_tabs.h"
#include "core/settings_file.h"
#include "core/version.h"
#include "project/guard_install.h"

namespace {

const bool kNamed = (vermilion::set_program(madder::madder_program()), true);

TEST(MadderProgram, NamesItselfToTheEditor) {
    ASSERT_TRUE(kNamed);
    const vermilion::EditorProgram& program = vermilion::program();
    EXPECT_EQ(program.name, "Madder IDE");
    EXPECT_EQ(program.short_name, "Madder");
    EXPECT_EQ(program.command, "madder");
    EXPECT_EQ(program.folder, "madder");
    EXPECT_EQ(program.group, "ide");
    EXPECT_FALSE(program.version.empty());
    EXPECT_NE(program.version, vermilion::version()); // its own, not the editor's
}

TEST(MadderProgram, StartsEmptyKeepsNoTabsAndLeavesTheDefaultPrograms) {
    const vermilion::EditorProgram program = madder::madder_program();
    EXPECT_FALSE(program.starts_with_blank_page);
    EXPECT_FALSE(program.keeps_tabs);
    EXPECT_FALSE(program.takes_default_options);
}

// The editor's code resolves the IDE's files from program().folder; the guard, which gets the
// person's folders from the IDE, puts kMadderFolder below them (tests/guard: guard_ide_test and
// login_sweep_test hold its side).
TEST(MadderProgram, TheIdesFilesAreInTheFolderTheGuardReads) {
    const std::string below = std::string("/") + madder::kMadderFolder;
    EXPECT_EQ(vermilion::SettingsFile::default_path(),
              g_get_user_config_dir() + below + "/settings.ini");
    EXPECT_EQ(vermilion::default_state_path(), g_get_user_state_dir() + below + "/state.ini");
    EXPECT_EQ(madder::guard_install_places("/usr/bin/madder-guard").state_path,
              vermilion::default_state_path());
}

} // namespace
