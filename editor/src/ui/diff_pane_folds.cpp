// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The diff pane's folds: opened alone or all shown, a click on a marker and the pointer over it.

#include <algorithm>
#include <utility>

#include "ui/diff_pane.h"

namespace vermilion::ui {

bool DiffPane::fold_open(std::size_t index) const {
    if (index >= shown_folds_.size()) {
        return false;
    }
    return all_shown_ || std::find(opened_.begin(), opened_.end(), index) != opened_.end();
}

void DiffPane::open_fold(std::size_t index) {
    if (index >= shown_folds_.size() || fold_open(index)) {
        return;
    }
    vermilion::ui::open_fold(GTK_TEXT_BUFFER(shown_.get()), shown_tags_, shown_folds_[index]);
    opened_.push_back(index);
}

void DiffPane::show_all_folds(bool all) {
    if (shown_folds_.empty()) {
        return;
    }
    vermilion::ui::show_all_folds(shown_tags_, all);
    if (!all) {
        for (std::size_t index : opened_) {
            close_fold(GTK_TEXT_BUFFER(shown_.get()), shown_tags_, shown_folds_[index]);
        }
        opened_.clear();
    }
    all_shown_ = all;
}

void DiffPane::set_fold_listener(std::function<void(std::size_t)> clicked) {
    fold_listener_ = std::move(clicked);
}

bool DiffPane::click_at(double x, double y) {
    if (shown_ && gtk_text_buffer_get_has_selection(GTK_TEXT_BUFFER(shown_.get()))) {
        return false;
    }
    const std::size_t index = closed_marker_at(x, y);
    if (index >= shown_folds_.size()) {
        return false;
    }
    if (fold_listener_) {
        fold_listener_(index);
    }
    return true;
}

void DiffPane::hover_at(double x, double y) {
    set_pointer(closed_marker_at(x, y) < shown_folds_.size());
}

std::size_t DiffPane::closed_marker_at(double x, double y) const {
    if (shown_folds_.empty()) {
        return shown_folds_.size();
    }
    int buffer_x = 0;
    int buffer_y = 0;
    gtk_text_view_window_to_buffer_coords(GTK_TEXT_VIEW(view_), GTK_TEXT_WINDOW_WIDGET,
                                          static_cast<int>(x), static_cast<int>(y), &buffer_x,
                                          &buffer_y);
    GtkTextIter at;
    gtk_text_view_get_line_at_y(GTK_TEXT_VIEW(view_), &at, buffer_y, nullptr);
    int top = 0;
    int height = 0;
    gtk_text_view_get_line_yrange(GTK_TEXT_VIEW(view_), &at, &top, &height);
    if (buffer_y < top || buffer_y >= top + height) {
        return shown_folds_.size();
    }
    const int line = gtk_text_iter_get_line(&at);
    const std::size_t index = fold_of_marker(shown_folds_, static_cast<std::size_t>(line));
    if (index >= shown_folds_.size() || fold_open(index)) {
        return shown_folds_.size();
    }
    return index;
}

void DiffPane::set_pointer(bool hand) {
    pointer_on_marker_ = hand;
    gtk_widget_set_cursor_from_name(view_, hand ? "pointer" : "text");
}

} // namespace vermilion::ui
