// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Gives the keyboard back to the text once a menu of the main window has closed (LB-18).

#pragma once

#include <gtk/gtk.h>

#include <functional>

#include "ui/glib_timer.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// GTK 4.14 leaves the keyboard focus on the menu bar, or on the status bar's button, after a menu
// has closed, so what is typed next does not reach the text. This watches the window's focus: it
// remembers the last widget outside every menu, and outside the row of tabs, that had it, and once
// a menu has closed with nothing else taking the focus, that widget gets it back. It covers every
// popover of the window: the menu bar's, the status bar's and the right-click menu. Main loop only.
class MenuFocus {
public:
    // `window` is borrowed and must outlive this object. `fallback` gives the widget to focus when
    // the remembered one is gone or not shown (its tab was closed or left by the menu's own
    // command); it may give null, and then the focus stays where it is.
    MenuFocus(GtkWindow* window, std::function<GtkWidget*()> fallback);
    ~MenuFocus();

    MenuFocus(const MenuFocus&) = delete;
    MenuFocus& operator=(const MenuFocus&) = delete;

private:
    // The window's focus widget changed: remembers it, or watches the menu that it went into.
    void on_focus();
    // From the main loop, after a menu closed (its command has run by then): gives the focus back,
    // unless another menu is open or something else has taken the focus.
    void give_back();

    GtkWindow* window_; // borrowed
    std::function<GtkWidget*()> fallback_;
    GWeakRef before_; // the last focus widget outside the menus
    GWeakRef menu_;   // the menu that the focus went to last
    gtkx::SignalConnection focus_;
    gtkx::SignalConnection closed_;
    GlibTimer later_; // last, so that it goes first
};

} // namespace vermilion::ui
