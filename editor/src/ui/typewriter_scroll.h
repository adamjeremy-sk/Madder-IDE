// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Typewriter mode: the line with the cursor stays in the middle of the view while the text moves.

#pragma once

#include <gtk/gtk.h>

#include "ui/gtkx/async_guard.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// Keeps the cursor's line of one text view in the middle of the view's height while it is on (Adam,
// 2026-12-23). The text starts at the top as in any view, so the line is centred from half a view
// down; below the last line stands at least half a view of empty space, so that this one can be
// centred too. GTK lays the whole text out again when that space changes, so it grows in large
// steps (kSpaceStep) and not with every pixel of the window.
//
// What moves the text is the cursor when the keyboard or a command moves it: typing, the arrow
// keys, Undo, Find Next. A press of the mouse does not, nor what is selected while the button is
// down, so the text never slides away under the pointer; with `on_click` the line is centred when
// the button is let go. A turn of the wheel or a drag of the scroll bar scrolls as always, until
// the next move of the cursor. While neither has moved the text, the line also stays in the middle
// when the view changes its size or more of a long text is laid out.
//
// The scroll is made at once, without an animation, before the view is drawn: GTK's own scroll,
// which only brings the cursor into view, is never seen. Main loop only.
class TypewriterScroll {
public:
    // The empty space below the text is a multiple of this many pixels.
    static constexpr int kSpaceStep = 256;

    // `view` is borrowed and must outlive this object; it is already the child of its scrolled
    // window. It starts off, and then changes nothing.
    explicit TypewriterScroll(GtkTextView* view);
    ~TypewriterScroll();

    TypewriterScroll(const TypewriterScroll&) = delete;
    TypewriterScroll& operator=(const TypewriterScroll&) = delete;

    // Turns it on or off. On: the space below the text is made and the cursor's line centred. Off:
    // the space goes, and the text stays where it is as far as it can.
    void set(bool on, bool on_click);

    // What the handler of raw events tells: a button went down or up, the right one opened the
    // menu, the wheel was turned, the pointer moved with a button down or without one, or a key was
    // pressed. The last two also end a press whose end was never told, as after a drag that dropped
    // text. Public for the tests.
    void pointer_pressed();
    void pointer_released();
    void menu_opened();
    void pointer_moved(bool button_down) { pressed_ = pressed_ && button_down; }
    void wheel_turned() { let_go(); }
    void key_pressed() { pressed_ = false; }

    // Whether the line stands in the middle, or is about to, and stays there when the view changes:
    // nobody has scrolled away from it.
    bool holds() const { return on_ && (holding_ || wanted_); }

    // Leaves the text where it is until the cursor moves again; what a move before this call asked
    // for is not done any more. For a cursor that is only put back where it was.
    void let_go() { holding_ = wanted_ = false; }

private:
    void cursor_moved();
    void page_moved();
    void queue();
    static gboolean on_queued(gpointer ticket);
    void centre();
    void set_scroll();
    void view_changed();
    bool laid_out() const;
    int wanted_space() const;

    GtkTextView* view_;     // borrowed
    GtkAdjustment* scroll_; // borrowed; the vertical one of the scrolled window
    bool on_ = false;
    bool on_click_ = false;
    bool pressed_ = false;        // a button of the mouse is down
    bool moved_by_press_ = false; // the cursor has moved since it went down
    bool queued_ = false;         // on_queued() runs before the next drawing
    bool wanted_ = false;         // and centres the line then
    // The text stands where this object put it: neither the wheel nor the mouse has come since. A
    // change of the view's bounds then centres the line again.
    bool holding_ = false;
    gtkx::SignalConnection moved_;
    gtkx::SignalConnection paged_;
    gtkx::SignalConnection bounds_;
    gtkx::SignalConnection raw_events_;
    gtkx::AsyncGuard<TypewriterScroll> guard_{this}; // last member: it goes first
};

} // namespace vermilion::ui
