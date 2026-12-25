// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The folds in the buffer of a diff pane: the tags over its marker rows and its hidden rows.

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <vector>

#include "core/diff_rows.h"

namespace vermilion::ui {

// A pane tags the folds of its text this many at a time, one batch per idle call (amendment A13:
// 512 folds take at most about 8 ms).
inline constexpr std::size_t kDiffFoldBatch = 512;

// The three tags of the folds in one buffer (amendments A1 and A13). Row r is line r of the
// buffer; a tag over the rows `begin` to `end` (not included) covers line `begin` from its start
// to the start of line `end`, newlines included, or to the end of the buffer when `end` is its
// line count.
// - hidden: invisible; over the rows of every closed fold.
// - marker: over every marker row: the marker text colour, the marker row colour behind the text,
//   normal weight and style, no underline and no strikethrough, so the colours and fonts that
//   syntax highlighting gives a marker row (tags of a lower priority) do not show; invisible while
//   every fold is shown. GTK multiplies the scales of all tags, so a syntax style that scales its
//   text can still change the size of a marker's text.
// - opened: invisible; over the marker row of each fold opened alone.
// The three are made in this order, so each has a higher priority than the one before; syntax
// highlighting puts its own tags below every other. No tag ever has `invisible` set to false:
// GTK lays out a line in which such a tag begins (it does not pass over the line as hidden), so a
// marker row would keep its height when it is opened. Show All and folding again therefore set and
// unset `invisible` (its `invisible-set` flag) instead.
struct FoldTags {
    GtkTextTag* hidden = nullptr; // borrowed: the buffer's tag table owns the three
    GtkTextTag* marker = nullptr;
    GtkTextTag* opened = nullptr;
};

// Makes the three tags in the tag table of `buffer`, without names, in the order hidden, marker,
// opened; the marker's text colour is `text` and the colour behind its text is `row`. No tag is
// applied yet; every fold is closed and shown as a marker once tag_folds() has tagged it.
FoldTags add_fold_tags(GtkTextBuffer* buffer, const GdkRGBA& text, const GdkRGBA& row);

// Sets the text colour of the marker tag to `text` and the colour behind its text to `row`.
void set_marker_colours(const FoldTags& tags, const GdkRGBA& text, const GdkRGBA& row);

// Tags the folds `begin` to `end` (not included; `end` at most folds.size()) of `folds`, whose
// rows are lines of `buffer`: the marker tag over each one's marker row and the hidden tag over
// its rows.
void tag_folds(GtkTextBuffer* buffer, const FoldTags& tags, const std::vector<DiffFold>& folds,
               std::size_t begin, std::size_t end);

// Opens `fold` alone: takes the hidden tag off its rows and puts the opened tag over its marker
// row.
void open_fold(GtkTextBuffer* buffer, const FoldTags& tags, const DiffFold& fold);

// Closes `fold` again: puts the hidden tag back over its rows and takes the opened tag off its
// marker row.
void close_fold(GtkTextBuffer* buffer, const FoldTags& tags, const DiffFold& fold);

// Show All (`all` true): the hidden tag stops being invisible (`invisible-set` false) and the
// marker tag becomes invisible, so every fold's rows show and every marker hides, with two
// property changes and no change to the text or the tagged ranges. `all` false reverses both: the
// hidden tag is invisible again and the marker tag's `invisible-set` is false. Folds opened alone
// stay opened either way (close_fold() closes them).
void show_all_folds(const FoldTags& tags, bool all);

// The index in `folds` (in row order) of the fold whose marker row is `row`, found by a binary
// search; folds.size() when no fold has that marker row.
std::size_t fold_of_marker(const std::vector<DiffFold>& folds, std::size_t row);

} // namespace vermilion::ui
