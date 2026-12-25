// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Madder's names, folders and rules, with the version that CMake gives this one file.

#include "project/madder_program.h"

namespace madder {

vermilion::EditorProgram madder_program() {
    vermilion::EditorProgram program;
    program.name = "Madder IDE";
    program.short_name = "Madder";
    program.version = MADDER_VERSION;
    program.website = "https://github.com/adamjeremy-sk/Madder-IDE";
    program.command = "madder";
    program.folder = kMadderFolder;
    program.group = kIdeGroup;
    program.starts_with_blank_page = false;
    program.keeps_tabs = false;
    program.takes_default_options = false;
    return program;
}

} // namespace madder
