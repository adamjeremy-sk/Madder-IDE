// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The IDE `vermilion-ide`: its application ID, its recovery folder and its --help text; the editor
// base does the rest (run_program), asking core/editor_program.h where the IDE differs.

#include "core/editor_program.h"
#include "ui/program.h"

namespace {

// What --help and -h print: the light editor's text without --make-default and --revert-default,
// which the IDE refuses.
constexpr char kUsage[] =
    "Usage:\n  vermilion-ide [--] [FILE...]\n  vermilion-ide --diff [--] FILE1 FILE2\n  "
    "vermilion-ide --version\n\nOpens the files in tabs. A name that does not exist is created "
    "after a question.\nWith --diff, shows FILE1 against FILE2 in the Compare window "
    "instead.\nWith --version, prints the version.\nAfter --, every argument is a file name.\n";

} // namespace

int main(int argc, char** argv) {
    vermilion::ui::ProgramInfo ide;
    ide.application_id = vermilion::kIdeApplicationId;
    ide.program = vermilion::RecoveryProgram::Ide;
    ide.usage = kUsage;
    return vermilion::ui::run_program(ide, argc, argv);
}
