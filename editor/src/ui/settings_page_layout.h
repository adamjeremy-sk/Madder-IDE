// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The layout that the pages of the Settings window share: a grid and its rows.

#pragma once

#include <gtk/gtk.h>

namespace vermilion::ui {

inline constexpr int kSettingsMargin = 12;
inline constexpr int kSettingsSpacing = 10;

// The widget of a page in two columns (M2.8): a grid with a margin on all four sides and
// kSettingsSpacing between its rows and between its columns. Floating; the window's notebook takes
// it over.
inline GtkWidget* settings_grid() {
    GtkWidget* grid = gtk_grid_new(); // floating
    gtk_grid_set_row_spacing(GTK_GRID(grid), kSettingsSpacing);
    gtk_grid_set_column_spacing(GTK_GRID(grid), kSettingsSpacing);
    gtk_widget_set_margin_top(grid, kSettingsMargin);
    gtk_widget_set_margin_bottom(grid, kSettingsMargin);
    gtk_widget_set_margin_start(grid, kSettingsMargin);
    gtk_widget_set_margin_end(grid, kSettingsMargin);
    return grid;
}

// The first cell of a row that starts with words: a label whose text has a mnemonic, which
// activates `target` (the control, or the part of it that takes the focus). Floating.
inline GtkWidget* settings_label(const char* text, GtkWidget* target) {
    GtkWidget* label = gtk_label_new_with_mnemonic(text); // floating
    gtk_label_set_mnemonic_widget(GTK_LABEL(label), target);
    gtk_label_set_xalign(GTK_LABEL(label), 0.0F);
    return label;
}

// A new row under the last row of `grid`: `left` (a label or a check box) in the first column and
// `control` in the second, each at the start of its cell and centred in the row's height. The grid
// takes both over.
inline void settings_grid_row(GtkGrid* grid, GtkWidget* left, GtkWidget* control) {
    gtk_widget_set_halign(left, GTK_ALIGN_START);
    gtk_widget_set_valign(left, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(control, GTK_ALIGN_START);
    gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
    gtk_grid_attach_next_to(grid, left, nullptr, GTK_POS_BOTTOM, 1, 1);
    gtk_grid_attach_next_to(grid, control, left, GTK_POS_RIGHT, 1, 1);
}

// A new row under the last row of `grid` with `check` alone, across both columns, at the start of
// the row. The grid takes it over.
inline void settings_grid_wide_row(GtkGrid* grid, GtkWidget* check) {
    gtk_widget_set_halign(check, GTK_ALIGN_START);
    gtk_grid_attach_next_to(grid, check, nullptr, GTK_POS_BOTTOM, 2, 1);
}

} // namespace vermilion::ui
