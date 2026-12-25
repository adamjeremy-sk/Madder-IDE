// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// At a start, which of the last tabs' files open, which are skipped, and the status line for them.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "core/document_list.h"
#include "core/last_tabs.h"
#include "core/open_arguments.h"

namespace vermilion {

// The most tabs a start looks at (LB-14): a longer list in state.ini, damaged or written on
// purpose, must not open thousands of files.
inline constexpr std::size_t kReopenLimit = 50;

struct ReopenPlan {
    // The files to open, in tab order, each path once. The opener looks at each of them
    // (ui/file_opener.h); one that cannot be opened leaves through not_reopened().
    std::vector<std::string> paths;
    // One text per skipped file, in the order they were skipped.
    std::vector<std::string> messages;
    // The path to make active once they are open; empty when nothing opens, and once
    // tab_to_select() has selected it or given it up.
    std::optional<std::string> active;
    // The tab in front while the active one has not come (its share is slow; LB-31).
    std::optional<DocumentId> stand_in;
    // How many tabs were left out because the list was longer than kReopenLimit.
    std::size_t over_limit = 0;
};

// The first kReopenLimit tabs of `tabs`; when the active tab lies past them, the first
// kReopenLimit - 1 and then the active tab. `over_limit` counts the others. `active` is the active
// tab's path, or the first path when the active place is not one of them. Nothing asks the disk.
ReopenPlan plan_reopen(const LastTabs& tabs);

// The file at `path` cannot be opened, because it is `kind` (Missing, Directory or Other; File does
// nothing): it leaves `paths`, and `messages` gets missing_no_terminal_message, directory_message
// or not_regular_message of the full path as g_filename_display_name shows it. When it was
// `active`, the first path left is active.
void not_reopened(ReopenPlan& plan, const std::string& path, PathKind kind);

// Which tab of `list` to select, asked whenever the opener has nothing left to do now; empty for
// none. The first time it is the active tab, or the first one that is open when the active one is
// not: that one, or the blank page when nothing is open, stands in for it as long as its path is
// in `waiting` (the files that have not come). It is selected when it comes, unless the person has
// changed the text or the tab since.
std::optional<DocumentId> tab_to_select(ReopenPlan& plan, const DocumentList& list,
                                        const std::vector<std::string>& waiting);

// The path of the active tab that has not come, while its stand-in is in front and unchanged, or
// before anything stands in for it: at a quit it is still the active one. Empty otherwise.
std::optional<std::string> active_not_come(const ReopenPlan& plan, const DocumentList& list);

// The status line for the tabs that did not reopen: "Not reopened: " and the messages joined by
// "; ", then, when `over_limit` is not 0, "N files over the limit of 50" ("1 file over ..." for
// one) after a "; " when messages came first. For example "Not reopened: /home/me/notes.txt does
// not exist; 70 files over the limit of 50". Empty when no file was skipped and none was over the
// limit.
std::string reopen_message(const ReopenPlan& plan);

} // namespace vermilion
