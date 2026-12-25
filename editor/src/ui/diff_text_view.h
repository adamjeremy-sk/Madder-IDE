// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The text view of a diff pane: a GtkSourceView that paints each row's colour below its text.

#pragma once

#include <gtk/gtk.h>

#include <array>
#include <cstddef>
#include <vector>

#include "core/diff_fill.h"

namespace vermilion::ui {

// What a diff text view paints: the runs of rows that have a colour (as shade_runs() gives them)
// and the colour of each RowShade, indexed by its value (the entry of None is never used). The
// band is the current change: the rows band_begin to band_end (not included) take the colour of
// their shade from `band` instead of `colours`; there is no band while the two are equal.
struct DiffPaint {
    std::vector<ShadeRun> runs;
    std::array<GdkRGBA, kRowShadeCount> colours{};
    std::size_t band_begin = 0;
    std::size_t band_end = 0;
    std::array<GdkRGBA, kRowShadeCount> band{};
};

// A new diff text view, as a floating reference like any new widget: a final subclass of
// GtkSourceView (amendment A11). GTK paints no line background on an empty line, so this view
// paints the rows itself. In the layer below the text it walks the rows in view from top to
// bottom; a row whose shade in the paint (shade_at() of its line number, row r being line r of
// the buffer) is not None gets a rectangle of the colour of that shade (from the band's colours
// for a row of the band), the visible width wide and the row's height high, painted before
// GtkSourceView paints its own part of the layer. Hidden (invisible) rows have no height, so they
// are passed over. Everything else is a plain GtkSourceView.
GtkWidget* diff_text_view_new();

// Sets the paint of `view` (made by diff_text_view_new()) and redraws it; nullptr paints nothing.
// The paint is borrowed: its owner keeps it alive while it is set and sets nullptr before it goes
// away. After changing the paint in place, call this again with the same pointer to redraw.
void diff_text_view_set_paint(GtkWidget* view, const DiffPaint* paint);

// The paint that `view` (made by diff_text_view_new()) has, nullptr when none is set.
const DiffPaint* diff_text_view_paint(GtkWidget* view);

// True when `widget` is a diff text view; false for any other widget and for nullptr.
bool is_diff_text_view(GtkWidget* widget);

} // namespace vermilion::ui
