// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// --make-default and --revert-default: the user's default programs for the editor's types
// (core/make_default.h), changed in their own mimeapps.list as text; GIO finds the programs.

#pragma once

#include <string>

namespace vermilion {

// What --make-default or --revert-default leaves for main(): the text for standard output, the
// text for standard error, and the exit status.
struct DefaultsOutcome {
    std::string out;
    std::string err;
    int status = 0;
};

// The user's own mimeapps.list: $XDG_CONFIG_HOME/mimeapps.list (g_get_user_config_dir()), the
// file GIO reads the user's choices from.
std::string user_mimeapps_path();

// --make-default for the program whose desktop entry is `own_id` and whose group in state.ini
// (core/last_tabs.h) is `group`. When GIO finds no such installed entry, nothing changes: the
// error is not_installed_message() and the status 1. When the user's mimeapps.list cannot be read
// (other than missing) or is not a key file ("Could not read <path>: it is not a valid
// mimeapps.list"), nothing changes and the status is 1. Otherwise it records the user's choices
// first (record_before_make_default over the record already in state.ini and the user's
// mimeapps.list; a missing file is no choices); when state.ini cannot be written, nothing else
// changes and the status is 1. Then it writes apply_make_default's text, when it differs from the
// file's, through rewrite_file (core/file_rewrite.h: the mode kept and, when the file is a symbolic
// link, the link; LB-8), making the user's config folder first when it is missing; a failed write
// gives "Could not write <path>: <reason>" and the status 1. The output is make_default_report()
// with the number of types whose default GIO gives as `own_id` before the write and the number
// defaults_after_make_default() gives over the user's desktop-specific files (a desktop-specific
// setting can keep a type with another program; a repeat run changes nothing). GIO is not asked
// after the write: it would still answer from the file as it read it.
DefaultsOutcome make_default(const std::string& own_id, const char* group);

// --revert-default for the same program: plan_revert over the record in state.ini and the user's
// mimeapps.list (a program counts as installed when GIO finds its entry), apply_revert to the
// file's text, the file written once and only when its text changed, through rewrite_file
// (core/file_rewrite.h: its mode kept and, when it is a symbolic link, the link; LB-8), then the
// record emptied in state.ini when it held anything. The output is revert_default_report() with the
// number of PutBack and Remove steps.
// When the file cannot be read (other than missing) or written, or state.ini cannot be written,
// the error says which and the status is 1; a failed write of the file leaves the record as it
// was.
DefaultsOutcome revert_default(const std::string& own_id, const char* group);

} // namespace vermilion
