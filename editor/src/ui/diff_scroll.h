// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The linked scrolling of the two diff panes: up and down by row, sideways by value.

#pragma once

#include <gtk/gtk.h>

#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// Links the scrolling of two text views, the left and the right pane of the diff view (M2.6,
// amendments A4 and A12): when one of them is scrolled, the other follows. Each view keeps its own
// adjustments (those of its scrolled window); the link never shares one, it sets values.
//
// Up and down the link goes by row, because a row can be higher in one pane than in the other (a
// line of another script against a filler): the view that follows shows the same top row as the
// one that moved, as far into it (the same fraction of that row's height in each view). Sideways
// it goes by value: the same horizontal value. GTK keeps every value within its view's bounds, so
// a view that cannot go as far stops at its end, and the other keeps its value.
//
// The link keeps the position it wants on each axis: the one the user scrolled to last, taken
// from the view that moved last. Every value change of that view is a move. A value change of the
// other view, the one that follows, is a move too, unless that view already shows the position
// (its value is less than one pixel from it, or as near as its bounds allow): GTK rounds the values
// of its animated scrolls and keeps values within bounds, and passing those changes back would
// stop the animation of the view that moved or pull it back. A move takes the position from the
// view that changed, which is then the view that moved last, and sets the other view to it. When
// the bounds of either view change (more text laid out, a new size) and it no longer shows the
// position, it is set to it again. While the link sets a value it ignores every change reported.
// While either view is not mapped (not on the screen, or being taken off it) it ignores every
// change too: GTK ends a view's animated scroll as it takes the view off the screen, and a value
// set from inside that breaks GTK's count of its animations (GLib and GDK log critical messages).
// GTK's text view sets one itself there when lines above the view had no height yet, so a view that
// is taken off the screen has its animated scrolls ended first, where they are.
// Before the first move of an axis, and after forget(), the link wants no position on it, and any
// change is a move. Main loop only.
class DiffScroll {
public:
    // Links `left` and `right` (borrowed; each must already be the child of its scrolled window and
    // outlive the link, with the same adjustments). The link wants no position yet and sets no
    // value.
    DiffScroll(GtkTextView* left, GtkTextView* right);
    // Disconnects from the adjustments (nothing is set).
    ~DiffScroll() = default;

    DiffScroll(const DiffScroll&) = delete;
    DiffScroll& operator=(const DiffScroll&) = delete;

    // Wants no position on either axis (for a new text): until the next move nothing follows, and
    // a change of bounds sets nothing.
    void forget();

private:
    // One direction of the link: the two adjustments (borrowed), the position it wants and the
    // view that moved last. A vertical position is a row (a line of the buffer) and the fraction of
    // that row's height above the top of the view; a horizontal one is a value.
    struct Axis {
        bool vertical = false;
        GtkAdjustment* adjustment[2] = {nullptr, nullptr};
        gtkx::SignalConnection value_changed[2];
        gtkx::SignalConnection changed[2];
        bool wanted = false;
        int leader = 0; // the view that moved last: 0 left, 1 right
        int row = 0;
        double into = 0.0;
        double value = 0.0;
    };

    // Connects `axis` to the vertical or horizontal adjustments of both views.
    void connect(Axis& axis, bool vertical);
    // "value-changed" of view `side` on `axis`: a move, or nothing (see above).
    void moved(Axis& axis, int side);
    // "changed" (the bounds) of view `side` on `axis`: sets it to the position again when needed.
    void bounds_changed(Axis& axis, int side);
    // True while both views are mapped (on the screen).
    bool mapped() const;
    // Ends the animated scrolls of view `side`, which stays where it is; nothing is reported.
    void stop(int side);
    // Takes the position of `axis` from view `side`.
    void take(Axis& axis, int side);
    // The value that shows the position of `axis` in view `side`, within that view's bounds.
    double wanted_value(const Axis& axis, int side) const;
    // True when the value of view `side` is less than one pixel from wanted_value().
    bool shows(const Axis& axis, int side) const;
    // Sets view `side` to the position of `axis`, ignoring the changes this reports.
    void set(const Axis& axis, int side);

    GtkTextView* view_[2] = {nullptr, nullptr}; // borrowed
    bool setting_ = false;
    // Declared last, so they are disconnected first.
    Axis vertical_;
    Axis horizontal_;
    gtkx::SignalConnection unmapped_[2];
};

} // namespace vermilion::ui
