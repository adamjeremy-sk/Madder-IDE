// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the person can do with one change of a comparison whose right side is an open document.

#pragma once

#include <string_view>

#include "core/diff_rows.h"
#include "core/text_merge.h"

namespace vermilion {

enum class DiffChoice {
    UseLeft,  // the left side's lines take the place of the document's
    UseBoth,  // the document's lines stay, and the left side's come right below them
    KeepMine, // nothing changes: a place that a merge left open is decided
};

// Whether `choice` means anything for `change`: UseBoth needs lines on both sides (without lines on
// the left it would do nothing, without lines in the document it would be UseLeft), KeepMine an
// open place.
bool can_choose(const DiffChange& change, DiffChoice choice);

// The edit of the right text that makes `choice` for `change`, for UseLeft and UseBoth. Both texts
// have LF line endings, as in DiffSide::text.
MergeEdit choice_edit(std::string_view left, std::string_view right, const DiffChange& change,
                      DiffChoice choice);

} // namespace vermilion
