// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The start of an editor program: everything main() does, for the program a ProgramInfo names.

#pragma once

#include "core/editor_program.h"

namespace vermilion::ui {

// What makes one editor program different from another. The two C strings are borrowed and must
// outlive run_program() (string literals do).
struct ProgramInfo {
    // The application ID: the name of the single instance, of the windows' icon and of the
    // desktop entry's file.
    const char* application_id = nullptr;
    // Its names, folders and rules, which the whole process then follows (vermilion::program()).
    EditorProgram program;
    // What --help and -h print.
    const char* usage = nullptr;
};

// Answers --help, -h and --version at once, before GTK starts (core/early_option.h); otherwise
// registers the resources, then runs the GtkApplication of `info` on the command line of this
// launch: an activation, files from the command line, or --diff. Returns main()'s exit status.
int run_program(const ProgramInfo& info, int argc, char** argv);

} // namespace vermilion::ui
