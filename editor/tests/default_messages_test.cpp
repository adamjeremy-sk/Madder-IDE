// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the lines --make-default and --revert-default print.

#include "core/default_messages.h"

#include <gtest/gtest.h>

#include <string>

using vermilion::make_default_report;
using vermilion::revert_default_report;

TEST(MakeDefaultReport, EveryTypeTakenOver) {
    EXPECT_EQ(make_default_report(0, 33, 33),
              "Vermilion is the default for 33 of 33 types.\n"
              "A file manager that is already open may need a restart to see the change.\n");
}

TEST(MakeDefaultReport, OneTypeLeftWithAnotherProgram) {
    EXPECT_EQ(make_default_report(0, 32, 33),
              "Vermilion is the default for 32 of 33 types.\n"
              "1 stays with another program (a desktop-specific setting wins).\n"
              "A file manager that is already open may need a restart to see the change.\n");
}

TEST(MakeDefaultReport, SomeTypesLeftWithOtherPrograms) {
    EXPECT_EQ(make_default_report(3, 28, 33),
              "Vermilion is the default for 28 of 33 types.\n"
              "5 stay with other programs (a desktop-specific setting wins).\n"
              "A file manager that is already open may need a restart to see the change.\n");
    EXPECT_EQ(make_default_report(0, 0, 33),
              "Vermilion is the default for 0 of 33 types.\n"
              "33 stay with other programs (a desktop-specific setting wins).\n");
}

TEST(MakeDefaultReport, ARepeatRunChangesNothingSoNoRestartLine) {
    EXPECT_EQ(make_default_report(33, 33, 33), "Vermilion is the default for 33 of 33 types.\n");
    EXPECT_EQ(make_default_report(32, 32, 33),
              "Vermilion is the default for 32 of 33 types.\n"
              "1 stays with another program (a desktop-specific setting wins).\n");
}

TEST(RevertDefaultReport, ProgramsBackAndSystemDefaults) {
    EXPECT_EQ(revert_default_report(2, 31),
              "Your earlier programs are back for 2 types.\n"
              "31 types use the system's default again.\n"
              "A file manager that is already open may need a restart to see the change.\n");
}

TEST(RevertDefaultReport, OneOfEach) {
    EXPECT_EQ(revert_default_report(1, 1),
              "Your earlier program is back for 1 type.\n"
              "1 type uses the system's default again.\n"
              "A file manager that is already open may need a restart to see the change.\n");
}

TEST(RevertDefaultReport, OnlyOneKind) {
    EXPECT_EQ(revert_default_report(3, 0),
              "Your earlier programs are back for 3 types.\n"
              "A file manager that is already open may need a restart to see the change.\n");
    EXPECT_EQ(revert_default_report(0, 33),
              "33 types use the system's default again.\n"
              "A file manager that is already open may need a restart to see the change.\n");
}

TEST(RevertDefaultReport, NothingToRevert) {
    EXPECT_EQ(revert_default_report(0, 0),
              "Vermilion was not your default for any of its types: nothing changed.\n");
}

TEST(NotInstalledMessage, NamesTheMissingEntry) {
    EXPECT_EQ(vermilion::not_installed_message("io.github.adamjeremy_sk.Vermilion.desktop"),
              "Vermilion is not installed: there is no io.github.adamjeremy_sk.Vermilion.desktop "
              "in the applications folders.\n");
}
