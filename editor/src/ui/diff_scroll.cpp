// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Keeps the two diff panes scrolled together: moves, changes that are not moves, new bounds.

#include "ui/diff_scroll.h"

#include <algorithm>
#include <cmath>

namespace {

constexpr double kNear = 1.0;

double within(GtkAdjustment* adjustment, double value) {
    const double upper = gtk_adjustment_get_upper(adjustment);
    const double page = gtk_adjustment_get_page_size(adjustment);
    const double lower = gtk_adjustment_get_lower(adjustment);
    value = std::min(value, upper - page);
    value = std::max(value, lower);
    return value;
}

} // namespace

namespace vermilion::ui {

DiffScroll::DiffScroll(GtkTextView* left, GtkTextView* right) {
    view_[0] = left;
    view_[1] = right;
    connect(vertical_, true);
    connect(horizontal_, false);
    for (int side = 0; side < 2; ++side) {
        // The view leaves the screen before its scrolled window does, which is where GTK ends the
        // scrolls. `this` owns the connection and outlives it.
        unmapped_[side] = gtkx::connect<void(GtkWidget*)>(view_[side], "unmap",
                                                          [this, side](GtkWidget*) { stop(side); });
    }
}

void DiffScroll::connect(Axis& axis, bool vertical) {
    axis.vertical = vertical;
    for (int side = 0; side < 2; ++side) {
        axis.adjustment[side] = vertical
                                    ? gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view_[side]))
                                    : gtk_scrollable_get_hadjustment(GTK_SCROLLABLE(view_[side]));
        // `this` and `axis` are members of the link, which owns these connections and outlives
        // them.
        axis.value_changed[side] = gtkx::connect<void(GtkAdjustment*)>(
            axis.adjustment[side], "value-changed",
            [this, &axis, side](GtkAdjustment*) { moved(axis, side); });
        axis.changed[side] = gtkx::connect<void(GtkAdjustment*)>(
            axis.adjustment[side], "changed",
            [this, &axis, side](GtkAdjustment*) { bounds_changed(axis, side); });
    }
}

void DiffScroll::forget() {
    vertical_.wanted = false;
    horizontal_.wanted = false;
}

void DiffScroll::moved(Axis& axis, int side) {
    if (setting_ || !mapped() || (axis.wanted && side != axis.leader && shows(axis, side))) {
        return;
    }
    take(axis, side);
    set(axis, 1 - side);
}

void DiffScroll::bounds_changed(Axis& axis, int side) {
    if (setting_ || !mapped() || !axis.wanted || shows(axis, side)) {
        return;
    }
    set(axis, side);
}

void DiffScroll::stop(int side) {
    for (const Axis* axis : {&vertical_, &horizontal_}) {
        // The value it has already: GTK ends the animation and reports no change.
        GtkAdjustment* adjustment = axis->adjustment[side];
        gtk_adjustment_set_value(adjustment, gtk_adjustment_get_value(adjustment));
    }
}

bool DiffScroll::mapped() const {
    return gtk_widget_get_mapped(GTK_WIDGET(view_[0])) != FALSE &&
           gtk_widget_get_mapped(GTK_WIDGET(view_[1])) != FALSE;
}

void DiffScroll::take(Axis& axis, int side) {
    const double value = gtk_adjustment_get_value(axis.adjustment[side]);
    axis.wanted = true;
    axis.leader = side;
    axis.value = value;
    if (!axis.vertical) {
        return;
    }
    GtkTextIter line;
    int top = 0;
    gtk_text_view_get_line_at_y(view_[side], &line, static_cast<int>(std::floor(value)), &top);
    int height = 0;
    gtk_text_view_get_line_yrange(view_[side], &line, &top, &height);
    axis.row = gtk_text_iter_get_line(&line);
    axis.into = height > 0 ? std::clamp((value - top) / height, 0.0, 1.0) : 0.0;
}

double DiffScroll::wanted_value(const Axis& axis, int side) const {
    double value = axis.value;
    if (axis.vertical) {
        GtkTextIter line;
        gtk_text_buffer_get_iter_at_line(gtk_text_view_get_buffer(view_[side]), &line, axis.row);
        int top = 0;
        int height = 0;
        gtk_text_view_get_line_yrange(view_[side], &line, &top, &height);
        value = top + axis.into * height;
    }
    return within(axis.adjustment[side], value);
}

bool DiffScroll::shows(const Axis& axis, int side) const {
    return std::fabs(gtk_adjustment_get_value(axis.adjustment[side]) - wanted_value(axis, side)) <
           kNear;
}

void DiffScroll::set(const Axis& axis, int side) {
    setting_ = true;
    gtk_adjustment_set_value(axis.adjustment[side], wanted_value(axis, side));
    setting_ = false;
}

} // namespace vermilion::ui
