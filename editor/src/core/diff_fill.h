// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// How a diff pane is filled: the colour of each of its rows, as runs, and the slices of its text.

#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

#include "core/diff_rows.h"

namespace vermilion {

// A pane's text goes into its buffer this many bytes at a time, in whole lines, one slice per
// step of the main loop (probe: slices of about 256 KB take about 10 ms each).
inline constexpr std::size_t kDiffFillSlice = 256 * 1024;

// The left pane shows the left text (a), the right pane the right text (b).
enum class PaneSide {
    Left,
    Right,
};

// The colour of a row in one pane, painted across the whole row below its text (amendment A11).
enum class RowShade {
    None,    // a Same row: the scheme's own background
    Removed, // a Removed row, in the left pane
    Added,   // an Added row, in the right pane
    Changed, // a Changed row, in both panes
    Filler,  // the empty side of a row: a Removed row in the right pane, an Added row in the left
    Marker,  // the marker row of a fold, in both panes
};

// The number of RowShade values, for tables indexed by them.
inline constexpr std::size_t kRowShadeCount = 6;

// The rows `begin` to `end` (not included) of a pane, all of the colour `shade`.
struct ShadeRun {
    RowShade shade = RowShade::None;
    std::size_t begin = 0;
    std::size_t end = 0;
};

// The colour of `row` in the pane on `side`.
RowShade row_shade(const DiffRow& row, PaneSide side);

// The rows of `layout` whose colour in the pane on `side` is not None, as runs in row order:
// neighbouring rows of one colour make one run, so two runs that touch differ in colour. Empty
// when every row is None.
std::vector<ShadeRun> shade_runs(const DiffLayout& layout, PaneSide side);

// The colour of `row`: the shade of the run of `runs` (as shade_runs() gives them) that holds it,
// None when no run does. A binary search, so it is cheap for every row in view.
RowShade shade_at(const std::vector<ShadeRun>& runs, std::size_t row);

// The end of the slice of `text` that starts at `from` (0, or the end of the slice before): the
// size of `text` when at most `target` bytes are left; otherwise the position just after the last
// LF among the next `target` bytes, or, when they hold no LF (a line longer than `target`), just
// after the first LF after them, or the size of `text` when there is none. So a slice is always
// whole lines, and at least one line.
std::size_t next_slice_end(std::string_view text, std::size_t from, std::size_t target);

} // namespace vermilion
