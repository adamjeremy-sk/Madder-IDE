// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The diff window: the bar with its buttons above the diff view, and the window's keys.

#pragma once

#include <gtk/gtk.h>

#include <array>
#include <functional>

#include "ui/diff_find.h"
#include "ui/diff_view.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// The diff window opens wide enough for two panes of this many columns (DiffView::text_width)...
inline constexpr int kDiffOpenColumns = 80;
// ...and high enough for this many lines in each pane (DiffView::text_height).
inline constexpr int kDiffOpenLines = 36;

// The separate, non-modal, read-only window that shows a diff (M2.6, design item 1), titled
// window_title("Compare") ("Vermilion Editor Compare" in the light editor), with the classes
// "vm-main" (the classic look) and "vm-diff". Its child is a vertical box: the bar (a box of the
// class "vm-diff-bar" holding the buttons Previous Change, Next Change, Refresh, the fold button
// and Find, in that order), then the diff view. Main loop only.
class DiffWindow {
public:
    // What the window needs from its owner.
    struct Host {
        // F5 or the Refresh button: compare the two sides again. May be empty.
        std::function<void()> refresh;
        // Ctrl+Z: take the latest choice back. May be empty.
        std::function<void()> take_back = {};
    };

    // Creates the window for `app`, hidden, with no menu bar. With a `parent` (borrowed; may be
    // null) the window is transient for it and destroyed with it. GTK owns the window; this
    // object must be destroyed when the window emits "destroy". Closing the window (Escape, or
    // the close button of the title bar) destroys it. The window's actions: "win.previous-change"
    // (Shift+F3 and the Previous Change button, tooltip "Previous change (Shift+F3)") calls the
    // view's previous_change(); "win.next-change" (F3 and the Next Change button, tooltip "Next
    // change (F3)") calls its next_change(); both are enabled only while the view's
    // change_count() is not 0 (the window is the view's changes listener), so their buttons are
    // greyed otherwise. "win.refresh" (F5 and the Refresh button, tooltip "Compare again (F5)")
    // calls refresh(); "win.toggle-folds" (F4 and the fold button) calls toggle_folds() and is
    // enabled only while the view's fold_count() is not 0 (the window is the view's folds
    // listener). The fold button names what it does next (amendment A13): "Show All" with the
    // tooltip "Show the unchanged lines (F4)", or "Fold Unchanged" with the tooltip "Fold the
    // unchanged lines (F4)" while the view's folds_shown(); every change of the folds goes to
    // find().folds_changed() first. "win.find" (Ctrl+F and the Find button, tooltip "Find text in
    // a pane (Ctrl+F)"; amendment A17) calls find().open(). "win.close" (Escape) calls close().
    // Their keys are set on `app` here; the main window's Find, Find Next and Find Previous have
    // the same keys as Find, Next Change and Previous Change, and each window runs its own action.
    // Between Next Change and Refresh stand the buttons of the choices (core/diff_choice.h) while
    // the view offers them: "Use Left" (Alt+L), "Use Both" (Alt+B) and, while a place is open,
    // "Keep Mine" (Alt+K), the actions "win.use-left", "win.use-both" and "win.keep-mine", each
    // enabled while the view can make it for the current change. "win.take-back" (Ctrl+Z) calls
    // take_back().
    // The window opens with room for kDiffOpenColumns columns and the gutter in each pane and
    // text_height(kDiffOpenLines) high, but no larger than its screen, and can be made smaller
    // afterwards.
    DiffWindow(GtkApplication* app, GtkWindow* parent, Host host);

    DiffWindow(const DiffWindow&) = delete;
    DiffWindow& operator=(const DiffWindow&) = delete;

    GtkWindow* window() const { return window_; }
    DiffView& view() { return view_; }
    // Find in the window's panes, with a timer on the main loop (GlibTimer).
    DiffFind& find() { return find_; }

    // Shows the window, or brings it forward.
    void present();

    // What "win.refresh" does: calls Host::refresh when it is set.
    void refresh();
    // What "win.take-back" does: calls Host::take_back when it is set.
    void take_back();
    // What "win.toggle-folds" does: the view's show_all_folds(true) when not every fold is shown,
    // otherwise its show_all_folds(false).
    void toggle_folds();
    // What "win.close" does: destroys the window, as the close button of the title bar does.
    void close();

private:
    // The parts of the constructor, in the order it calls them: the actions and their keys; the
    // bar above the view; the opening size.
    void add_actions(GtkApplication* app);
    void assemble();
    void set_opening_size();
    // Enables Previous Change and Next Change while the view has changes, else disables them.
    void update_changes();
    // Shows the buttons of the choices that are offered, and enables those that can be made.
    void update_choices();
    // Enables the fold button's action while the view has folds, else disables it, and gives the
    // button the label and the tooltip of what it does next.
    void update_folds();

    GtkWindow* window_ = nullptr;                // borrowed; GTK owns the window
    GtkWidget* fold_button_ = nullptr;           // borrowed; the bar owns it
    std::array<GtkWidget*, 3> choice_buttons_{}; // borrowed, too: one for each DiffChoice
    std::array<gtkx::SignalConnection, 3> letters_;
    Host host_;
    DiffView view_;
    // Declared after the view, which it borrows, so it goes first.
    DiffFind find_;
};

} // namespace vermilion::ui
