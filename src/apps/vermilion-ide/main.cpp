// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The IDE `vermilion-ide`: its application ID, its names and rules (core/editor_program.h) and its
// --help text; the editor base does the rest (run_program).

#include "project/ide_group.h"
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
    ide.application_id = "io.github.adamjeremy_sk.VermilionIde";
    ide.program.name = "Vermilion IDE";
    ide.program.command = "vermilion-ide";
    ide.program.group = vermilion::kIdeGroup;
    ide.program.starts_with_blank_page = false;
    ide.program.keeps_tabs = false;
    ide.program.takes_default_options = false;
    ide.usage = kUsage;
    return vermilion::ui::run_program(ide, argc, argv);
}
