// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Files dragged onto the window from a file manager are opened (LB-63).

#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <string>
#include <vector>

#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// Takes the files that are dropped anywhere on a widget, before the widgets in it: a text view
// takes a drop too, as text, and some file managers offer the names of the files that way. What is
// no file stays the text view's: a piece of text, and also a link from a browser, which comes in
// the same form as a file but leads to the web. Main loop only.
class FileDrop {
public:
    struct Callbacks {
        // The files on this computer among those dropped (absolute paths, at least one), in the
        // order in which they came.
        std::function<void(const std::vector<std::string>&)> open;
        // Those that are not, as on a phone or a server that is not mounted: a message and its
        // detail, one for all of them.
        std::function<void(const std::string&, const std::string&)> error;
    };

    // `widget` is borrowed.
    FileDrop(GtkWidget* widget, Callbacks callbacks);
    ~FileDrop();

    FileDrop(const FileDrop&) = delete;
    FileDrop& operator=(const FileDrop&) = delete;

    // The controller on the widget (borrowed), for the tests; valid while the widget lives.
    GtkDropTarget* target() const { return target_; }

private:
    // False for a drop that is none of files.
    bool take(const GValue* value);

    GtkDropTarget* target_; // borrowed; owned by the widget
    Callbacks callbacks_;
    gtkx::SignalConnection looked_;
    gtkx::SignalConnection dropped_;
};

} // namespace vermilion::ui
