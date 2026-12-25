// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The IDE `madder`: its application ID, its names and rules (project/madder_program.h) and its
// --help text; the editor does the rest (run_program).

#include "project/madder_program.h"
#include "ui/program.h"

namespace {

// What --help and -h print: Vermilion Editor's text without --make-default and --revert-default,
// which the IDE refuses.
constexpr char kUsage[] =
    "Usage:\n  madder [--] [FILE...]\n  madder --diff [--] FILE1 FILE2\n  madder --version\n\n"
    "Opens the files in tabs. A name that does not exist is created after a question.\n"
    "With --diff, shows FILE1 against FILE2 in the Compare window instead.\n"
    "With --version, prints the version.\nAfter --, every argument is a file name.\n";

} // namespace

int main(int argc, char** argv) {
    vermilion::ui::ProgramInfo ide;
    ide.application_id = "io.github.adamjeremy_sk.Madder";
    ide.program = madder::madder_program();
    ide.usage = kUsage;
    return vermilion::ui::run_program(ide, argc, argv);
}
