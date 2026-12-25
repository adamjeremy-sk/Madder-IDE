// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A column of small buttons in the gutter of a diff pane: one choice, at the rows that offer it.

#pragma once

#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <vector>

namespace vermilion::ui {

// A gutter renderer that draws a button with the symbolic icon `icon_name` (in the text's colour)
// at each of its rows, and nothing at the others. GtkSourceView's own renderer for icons draws
// symbolic ones without a colour, so black on a dark page too. Clicks come as the renderer's
// "activate" signal, only at a row with a button that is on. Floating.
GtkWidget* diff_choice_renderer_new(const char* icon_name);

// The rows with a button, in order; the renderer keeps a copy. `on` false draws them faint and
// takes no clicks.
void diff_choice_renderer_set_rows(GtkWidget* renderer, std::vector<std::size_t> rows, bool on);

// Where a gutter draws a row, in pixels; a hidden row of a fold has no height. GtkSourceView 5.16
// has another function for it, and calls the one that 5.12 has outdated.
struct GutterRow {
    int top = 0;
    int height = 0;
};
GutterRow gutter_row(GtkSourceGutterLines* lines, guint row);

// Whether `row` has a button, and whether it is on.
bool diff_choice_renderer_has(GtkWidget* renderer, std::size_t row);
bool diff_choice_renderer_on(GtkWidget* renderer);

} // namespace vermilion::ui
