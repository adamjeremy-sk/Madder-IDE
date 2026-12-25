// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Find in the diff window: the Find window over the pane that last had the keyboard focus.

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <memory>

#include "ui/debounce_timer.h"
#include "ui/diff_view.h"
#include "ui/find_window.h"
#include "ui/gtkx/signal.h"
#include "ui/search_controller.h"

namespace vermilion::ui {

// Find in the diff window (M2.6 step 13; design item 11, amendments A8 and A17): the editor's Find
// window (FindWindow) with a SearchController of its own, so its text and options are not the
// editor's; no Replace. It searches the pane whose view last had the keyboard focus of the diff
// window, before either had it the right pane (A17), and moves with the focus while it is open.
//
// The folds are hidden text, and the search library does not search hidden text (amendment A8):
// - open() shows all folds;
// - while the Find window is open, a new report shows all folds as soon as both panes have it
//   (A17), and every change of the folds starts the search again, so the count is that of the
//   text in view.
// The controller searches only while the Find window is open: closing it takes the search and its
// highlights off the pane (A17), and open() brings back the same text. Main loop only.
class DiffFind {
public:
    // `window` (borrowed) is the diff window and `view` (borrowed) its body; both outlive this
    // object. The timer is the controller's (the pause after typing). From now on it watches which
    // widget of `window` has the focus ("notify::focus-widget"; a pane view that has it already
    // becomes searched_view() at once) and which buffer each pane view shows ("notify::buffer").
    // No window is made yet.
    DiffFind(GtkWindow* window, DiffView& view, std::unique_ptr<DebounceTimer> timer);
    // Destroys the Find window when it is still there.
    ~DiffFind();

    DiffFind(const DiffFind&) = delete;
    DiffFind& operator=(const DiffFind&) = delete;

    // Ctrl+F: shows all folds when the view has folds and not all of them are shown
    // (DiffView::show_all_folds(true)), makes the controller search the buffer of searched_view()
    // afresh (a new session, so the count is that of the text in view), then opens the Find window
    // (FindWindow::open), made at the first call, transient for `window`, with
    // selected_find_text() of that buffer.
    void open();

    // True while the Find window is shown.
    bool is_open() const;

    // The text view of the pane that Find searches: the pane view that last had the focus of
    // `window`, or the right pane's view before either had it.
    GtkTextView* searched_view() const { return searched_; }

    // What the diff window calls from the view's folds listener, every time the folds change.
    // While the Find window is open: when the view's fold_count() has just changed from 0 to more
    // (a new report is in both panes), shows all folds; then, either way, starts the search again
    // on the same buffer. While it is closed it only notes the fold count.
    void folds_changed();

    // The search, for the tests: it has a buffer exactly while the Find window is open.
    SearchController& controller() { return controller_; }
    // The Find window, for the tests: nullptr before the first open() and after GTK destroyed
    // the window.
    FindWindow* find_window() const { return find_.get(); }

private:
    // The diff window's "notify::focus-widget": when the focus is in a pane view, that view becomes
    // searched_view(), and the controller follows it while the Find window is open.
    void focus_moved();
    // A pane view's "notify::buffer": while the Find window is open, the controller follows the
    // buffer of searched_view() (a change in the other pane leaves it on the same buffer).
    void buffer_changed();
    // Makes the controller search the buffer that searched_view() shows; the same buffer again
    // changes nothing.
    void follow();
    // Drops the controller's session and makes a new one on the buffer that searched_view() shows.
    void restart();
    // Shows all folds when the view has folds and not all are shown; folds_changed() ignores the
    // call of the folds listener that this makes.
    void show_all();
    // The Find window was closed: the controller lets go of the buffer, and the diff window and
    // the searched pane get the focus back.
    void closed();

    GtkWindow* window_; // borrowed
    DiffView& view_;
    GtkTextView* searched_; // borrowed: one of the two pane views
    SearchController controller_;
    // Declared after the controller, which the Find window borrows, so it goes first.
    std::unique_ptr<FindWindow> find_;
    std::size_t folds_ = 0; // the view's fold_count() when folds_changed() last ran
    bool showing_ = false;  // show_all() is changing the folds
    gtkx::SignalConnection find_destroy_;
    gtkx::SignalConnection focus_signal_;
    gtkx::SignalConnection left_buffer_signal_;
    gtkx::SignalConnection right_buffer_signal_;
};

} // namespace vermilion::ui
