// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The words that differ between two versions of a line, for the diff window to mark.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "core/diff_myers.h"

namespace vermilion {

// Where more words than this differ, they are not told apart: all from the first to the last of
// them count as differing.
inline constexpr std::size_t kMostWordsDiffering = 500;

// The steps (core/diff_myers.h) for all the lines of one comparison together: a tenth of a second.
// After them only what two lines have in common at both ends is left out of their marks.
inline constexpr std::uint64_t kWordSteps = 20000000;

// Characters `begin` to `end` (not included) of a line.
struct WordSpan {
    std::size_t begin = 0;
    std::size_t end = 0;
};

struct ChangedWords {
    std::vector<WordSpan> left; // in order, never touching
    std::vector<WordSpan> right;
};

// What to mark in two lines (UTF-8, without their line ends) that stand beside each other. A word
// is a run of letters, digits, underscores and everything beyond ASCII; a run of blanks and any
// other character count as words of their own. Two marks with only blanks between them are one.
// Nothing is marked when the lines are equal, or have so little in common (less than a third of
// the longer one, blanks aside) that they are different lines rather than two versions of one.
// `work` counts the steps over many lines.
ChangedWords changed_words(std::string_view left, std::string_view right, MyersWork& work);

} // namespace vermilion
