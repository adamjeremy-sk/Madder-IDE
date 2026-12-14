// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// At a start, which of the last tabs' files open, which are skipped, and the status line for them.

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/last_tabs.h"
#include "core/open_arguments.h"

namespace vermilion {

// The most tabs a start looks at (LB-14): a longer list in state.ini, damaged or written on
// purpose, must not open thousands of files.
inline constexpr std::size_t kReopenLimit = 50;

struct ReopenPlan {
    // The regular files to open, in tab order, each path once.
    std::vector<std::string> paths;
    // One text per skipped file, in tab order.
    std::vector<std::string> messages;
    // The path to make active once they are open; empty when nothing opens.
    std::optional<std::string> active;
    // How many tabs were not looked at because the list was longer than kReopenLimit.
    std::size_t over_limit = 0;
};

// Sorts the tabs it looks at with `classify` (classify_path in the program), in tab order. It
// looks at the first kReopenLimit tabs; when the active tab lies past them, it looks at the first
// kReopenLimit - 1 and then the active tab. The others are never classified, and `over_limit`
// counts them. File: into `paths`, unless the same path is already there. Missing, Directory and
// Other: skipped, with missing_no_terminal_message, directory_message or not_regular_message of
// the full path as g_filename_display_name shows it. `active` is the active tab's path when it
// opens, otherwise the first path that opens.
ReopenPlan plan_reopen(const LastTabs& tabs,
                       const std::function<PathKind(const std::string&)>& classify);

// The status line for the tabs that did not reopen: "Not reopened: " and the messages joined by
// "; ", then, when `over_limit` is not 0, "N files over the limit of 50" ("1 file over ..." for
// one) after a "; " when messages came first. For example "Not reopened: /home/me/notes.txt does
// not exist; 70 files over the limit of 50". Empty when no file was skipped and none was over the
// limit.
std::string reopen_message(const ReopenPlan& plan);

} // namespace vermilion
