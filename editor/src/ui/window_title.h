// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The name the program's windows show, and their titles: the name run_program sets once for the
// process (EditorProgram::name).

#pragma once

#include <string>
#include <string_view>

namespace vermilion::ui {

// The program's name as run_program set it (g_get_application_name), or vermilion::program()'s when
// GLib has none (a test program never runs run_program). Borrowed; it lives as long as the process.
const char* shown_name();

// A window's title: shown_name(), then a space and `what` unless `what` is empty, as in
// "Vermilion Editor Help".
std::string window_title(std::string_view what);

} // namespace vermilion::ui
