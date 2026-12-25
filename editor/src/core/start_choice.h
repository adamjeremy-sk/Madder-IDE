// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the main window shows when the program starts: a blank page or the tabs of the last quit.

#pragma once

#include <string_view>

namespace vermilion {

// The choice "On start" of Settings. BlankPage: a new untitled document. ReopenTabs:
// the files that were open in tabs when the program was last quit.
enum class StartChoice { BlankPage, ReopenTabs };

// The text kept in settings.ini: "blank_page" or "reopen_tabs".
const char* start_choice_id(StartChoice choice);

// The inverse of start_choice_id. Blanks (space, tab) around the text are ignored and the case of
// ASCII letters does not matter. Anything else, the empty text included, gives BlankPage.
StartChoice parse_start_choice(std::string_view text);

} // namespace vermilion
