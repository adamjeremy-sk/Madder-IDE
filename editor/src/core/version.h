// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Version string of Vermilion Editor.

#pragma once

#include <string>
#include <string_view>

namespace vermilion {

// The version of the editor in this build, such as "0.1.0" or "0.1.0~rc1": project(VERSION) and
// VERMILION_VERSION_SUFFIX of the top CMakeLists.txt (M2.9b), never written by hand.
const char* version();

// The running program's version: its own (core/editor_program.h), or version() when it states none.
std::string program_version();

// What --version prints, without a newline: `name` (the program's name, core/editor_program.h), a
// space and program_version().
std::string version_line(std::string_view name);

} // namespace vermilion
