// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The plain messages of the diff window: why it cannot compare, identical texts, the formats.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/diff_source.h"

namespace vermilion {

// Why `side` cannot be compared, or an empty string when its problem is None. `name` names the
// side in the middle of a sentence ("the file on disk", "the text in the editor", or a quoted file
// name). Numbers are written with commas between thousands.
// TooLarge:     "Too large to compare: NAME is over 10 MB."
// Binary:       "Cannot compare: NAME looks like a binary file."
// LongLine:     "A line is too long to compare: NAME has a line of N characters, and the limit in
//               Settings is L." (N is side.longest_line, L is long_line_limit)
// CannotDecode: "Cannot compare: NAME is not valid E." (E is encoding_label(side.format))
// TooManyLines: "Too many lines to compare: NAME has N lines, and the limit is 1,000,000."
std::string side_problem_message(const DiffSide& side, std::string_view name,
                                 std::uint64_t long_line_limit);

// "The two texts are identical."
std::string identical_message();

// "Cannot compare: NAME is missing."
std::string missing_message(std::string_view name);

// "Cannot compare: NAME could not be read: REASON"
std::string read_error_message(std::string_view name, std::string_view reason);

// "No newline at the end of NAME": the note for a side whose text does not end with a newline.
std::string no_newline_note(std::string_view name);

// How the two sides are stored, for the status line. Each side reads "E, L": E its encoding label,
// L its line ending label ("LF", "CRLF", "CR") or "mixed line endings". The same on both sides:
// "E, L on both sides". Otherwise "E, L PLACE; E, L PLACE" with the two places ("on disk",
// "in the editor").
std::string formats_text(const DiffSide& left, const DiffSide& right, std::string_view left_place,
                         std::string_view right_place);

// The line above the panes once a side is not as it was compared, for its name ("the file on
// disk"): "The file on disk has changed since this comparison. Refresh (F5) compares again."
std::string changed_note(std::string_view name);

} // namespace vermilion
