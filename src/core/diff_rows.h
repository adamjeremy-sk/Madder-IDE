// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The rows of a diff: the blocks side by side, the list of changes, the folds and their texts.

#pragma once

#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "core/diff_engine.h"
#include "core/translate.h"

namespace vermilion {

// The rows of context kept in view before and after each change.
inline constexpr std::size_t kDiffContextRows = 3;

// An unchanged stretch folds only when at least this many rows would be hidden.
inline constexpr std::size_t kDiffFoldMinimum = 10;

// The line of a side that shows a filler or a marker: no line of its text.
inline constexpr std::size_t kDiffNoLine = std::numeric_limits<std::size_t>::max();

// The note of a change shown whole because a limit stopped the search there.
inline constexpr const char* kDiffLimitedNote =
    tr_later("More than 10,000 lines differ here: shown as one replaced block");
static_assert(kDiffGapCap == 10000, "kDiffLimitedNote names the gap cap");

enum class RowKind {
    Same,    // the same line on both sides
    Changed, // a line of the left text beside the line of the right text that replaced it
    Removed, // a line of the left text only; the right side shows a filler
    Added,   // a line of the right text only; the left side shows a filler
    Marker,  // the marker of a fold, the same text on both sides ("42 unchanged lines")
};

// One row of both panes. Each pane shows its rows in order, one line each.
struct DiffRow {
    RowKind kind = RowKind::Same;
    std::size_t left = kDiffNoLine;  // a line of the left text (a), or kDiffNoLine
    std::size_t right = kDiffNoLine; // a line of the right text (b), or kDiffNoLine
};

// The rows of one Changed block; those of two blocks can touch where one is a place. Rows and lines
// count from 0 and `end` is not included.
struct DiffChange {
    std::size_t row_begin = 0;
    std::size_t row_end = 0;
    std::size_t a_begin = 0; // the lines of the left text
    std::size_t a_end = 0;
    std::size_t b_begin = 0; // the lines of the right text
    std::size_t b_end = 0;
    bool limited = false;         // the block was shown whole (DiffBlock::limited)
    std::size_t place = kNoPlace; // the place that a merge left open (DiffBlock::place)
};

// The rows `begin` to `end` (not included) are hidden behind the Marker row `marker`, which is
// the row just before them. Every hidden row is a Same row.
struct DiffFold {
    std::size_t marker = 0;
    std::size_t begin = 0;
    std::size_t end = 0;
};

struct DiffLayout {
    std::vector<DiffRow> rows;
    std::vector<DiffChange> changes; // in row order
    std::vector<DiffFold> folds;     // in row order: the n-th Marker row belongs to folds[n]
};

// Lays out `blocks` (as diff_texts gives them: in order, covering both texts, the kinds taking
// turns). A Same block gives Same rows. A Changed block of `x` left and `y` right lines gives
// min(x, y) Changed rows pairing the lines by position, then Removed rows for the left lines left
// over or Added rows for the right lines left over. A Same block keeps kDiffContextRows rows in
// view next to each change beside it; the rows between are hidden behind a marker when there are
// at least kDiffFoldMinimum of them. Nothing folds when there is no change.
DiffLayout diff_layout(const std::vector<DiffBlock>& blocks);

// "42 unchanged lines" ("1 unchanged line"), with commas between thousands.
std::string fold_marker_text(std::size_t lines);

// The status line text of change `index` (from 0): "Change 3 of 12: lines 118 to 124 on disk,
// lines 118 to 127 in the editor". Each side reads "lines X to Y", "line X" or "no lines", then
// its place ("on disk", "in the editor"); line numbers count from 1, with commas between
// thousands. An open place is counted among the open places: "Undecided 1 of 2: ...". A limited
// change ends with ". " and kDiffLimitedNote. Empty when `index` is not
// below the number of changes.
std::string change_text(const DiffLayout& layout, std::size_t index, std::string_view left_place,
                        std::string_view right_place);

} // namespace vermilion
