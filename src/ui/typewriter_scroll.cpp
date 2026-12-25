// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Follows the cursor of a text view with its scroll position, and tells a key from the mouse.

#include "ui/typewriter_scroll.h"

#include <algorithm>
#include <cmath>

namespace vermilion::ui {

namespace {

constexpr int kButtons = GDK_BUTTON1_MASK | GDK_BUTTON2_MASK | GDK_BUTTON3_MASK;

} // namespace

// The raw events are read at the scrolled window, whose scroll bar is no part of the view, and on
// their way down to it: before every gesture of the view, whoever added it, which may move the
// cursor (the right-click menu does) or claim the press for itself.
TypewriterScroll::TypewriterScroll(GtkTextView* view)
    : view_(view), scroll_(gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view))) {
    moved_ = gtkx::connect<void(GObject*, GParamSpec*)>(
        gtk_text_view_get_buffer(view_), "notify::cursor-position",
        [this](GObject*, GParamSpec*) { cursor_moved(); });
    paged_ = gtkx::connect_after<void(GtkTextView*, GtkMovementStep, gint, gboolean)>(
        view_, "move-cursor", [this](GtkTextView*, GtkMovementStep step, gint, gboolean) {
            if (step == GTK_MOVEMENT_PAGES) {
                page_moved();
            }
        });
    // This comes while GTK lays the view out, before it is drawn.
    bounds_ = gtkx::connect<void(GtkAdjustment*)>(scroll_, "changed",
                                                  [this](GtkAdjustment*) { view_changed(); });
    GtkEventController* raw = gtk_event_controller_legacy_new();
    gtk_event_controller_set_propagation_phase(raw, GTK_PHASE_CAPTURE);
    raw_events_ = gtkx::connect<gboolean(GtkEventControllerLegacy*, GdkEvent*)>(
        raw, "event", [this](GtkEventControllerLegacy*, GdkEvent* event) -> gboolean {
            switch (gdk_event_get_event_type(event)) {
            case GDK_BUTTON_PRESS:
                if (gdk_button_event_get_button(event) == GDK_BUTTON_SECONDARY) {
                    menu_opened();
                    break;
                }
                pointer_pressed();
                break;
            case GDK_TOUCH_BEGIN:
                pointer_pressed();
                break;
            case GDK_MOTION_NOTIFY:
                pointer_moved((gdk_event_get_modifier_state(event) & kButtons) != 0);
                break;
            case GDK_BUTTON_RELEASE:
            case GDK_TOUCH_END:
            case GDK_TOUCH_CANCEL:
                pointer_released();
                break;
            case GDK_SCROLL:
                wheel_turned();
                break;
            case GDK_KEY_PRESS:
                key_pressed();
                break;
            default:
                break;
            }
            return FALSE;
        });
    gtk_widget_add_controller(gtk_widget_get_parent(GTK_WIDGET(view_)), raw); // takes it over
}

TypewriterScroll::~TypewriterScroll() = default;

void TypewriterScroll::set(bool on, bool on_click) {
    on_click_ = on_click;
    if (on == on_) {
        return;
    }
    on_ = on;
    let_go();
    if (on) {
        gtk_text_view_set_bottom_margin(view_, wanted_space());
        queue();
    } else {
        gtk_text_view_set_bottom_margin(view_, 0);
    }
}

void TypewriterScroll::pointer_pressed() {
    pressed_ = true;
    moved_by_press_ = false;
    let_go();
}

// The menu takes the button's release for itself. The cursor moves, if it does, while this event is
// handled, so the press is over once the main loop goes on.
void TypewriterScroll::menu_opened() {
    pointer_pressed();
    g_idle_add_full(
        G_PRIORITY_HIGH_IDLE,
        [](gpointer ticket) -> gboolean {
            TypewriterScroll* self = gtkx::AsyncGuard<TypewriterScroll>::take(ticket);
            if (self != nullptr) {
                self->pressed_ = false;
            }
            return G_SOURCE_REMOVE;
        },
        guard_.ticket(), nullptr);
}

void TypewriterScroll::pointer_released() {
    if (!pressed_) {
        return;
    }
    pressed_ = false;
    if (moved_by_press_ && on_click_) {
        queue();
    }
}

void TypewriterScroll::cursor_moved() {
    if (pressed_) {
        moved_by_press_ = true;
        return;
    }
    queue();
}

// Page Down on the last line scrolls into the space below it, and GTK counts how far for the next
// Page Up, which then does nothing. Putting the cursor where it is makes GTK forget that.
void TypewriterScroll::page_moved() {
    if (!on_) {
        return;
    }
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(view_); // borrowed
    GtkTextIter cursor;
    gtk_text_buffer_get_iter_at_mark(buffer, &cursor, gtk_text_buffer_get_insert(buffer));
    if (gtk_text_iter_get_line(&cursor) == gtk_text_buffer_get_line_count(buffer) - 1) {
        gtk_text_buffer_move_mark(buffer, gtk_text_buffer_get_insert(buffer), &cursor);
    }
    queue();
}

// After the event that moved the cursor and before the next drawing.
void TypewriterScroll::queue() {
    if (!on_) {
        return;
    }
    wanted_ = true;
    if (queued_) {
        return;
    }
    queued_ = true;
    g_idle_add_full(G_PRIORITY_HIGH_IDLE, &TypewriterScroll::on_queued, guard_.ticket(), nullptr);
}

gboolean TypewriterScroll::on_queued(gpointer ticket) {
    TypewriterScroll* self = gtkx::AsyncGuard<TypewriterScroll>::take(ticket);
    if (self != nullptr) {
        self->queued_ = false;
        if (self->on_ && self->wanted_) {
            self->wanted_ = false;
            self->centre();
        }
    }
    return G_SOURCE_REMOVE;
}

void TypewriterScroll::centre() {
    const int space = wanted_space();
    if (gtk_text_view_get_bottom_margin(view_) != space) {
        gtk_text_view_set_bottom_margin(view_, space);
    }
    holding_ = true;
    if (laid_out()) {
        set_scroll();
        return;
    }
    // GTK goes to the cursor and lays its surroundings out on the way; the line is centred when it
    // tells of that (view_changed()), or here when it has done it at once.
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(view_); // borrowed
    gtk_text_view_scroll_to_mark(view_, gtk_text_buffer_get_insert(buffer), 0.0, FALSE, 0.0, 0.0);
    view_changed();
}

// A new line at the end, whose height was not in the bounds yet, more of the text laid out, a
// window of another height, or GTK on its way to the cursor. The space is not changed from here,
// because that lays the text out again.
void TypewriterScroll::view_changed() {
    if (!on_ || !holding_ || !laid_out()) {
        return;
    }
    set_scroll();
    if (gtk_text_view_get_bottom_margin(view_) != wanted_space()) {
        queue();
    }
}

void TypewriterScroll::set_scroll() {
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(view_); // borrowed
    GtkTextIter cursor;
    gtk_text_buffer_get_iter_at_mark(buffer, &cursor, gtk_text_buffer_get_insert(buffer));
    GdkRectangle line;
    gtk_text_view_get_iter_location(view_, &cursor, &line);
    const double page = gtk_adjustment_get_page_size(scroll_);
    const double last = std::max(0.0, gtk_adjustment_get_upper(scroll_) - page);
    const double wanted = std::round(line.y + line.height / 2.0 - page / 2.0);
    gtk_adjustment_set_value(scroll_, std::clamp(wanted, 0.0, last));
}

// Whether the lines above the cursor's, up to half a view of them, have their heights. In a long
// text GTK gives them little by little, and until then they have none: to scroll to a line among
// them would show others, which then get their heights and push it away, over and over.
bool TypewriterScroll::laid_out() const {
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(view_); // borrowed
    GtkTextIter line;
    gtk_text_buffer_get_iter_at_mark(buffer, &line, gtk_text_buffer_get_insert(buffer));
    double above = gtk_adjustment_get_page_size(scroll_) / 2.0;
    while (above > 0 && gtk_text_iter_backward_line(&line) != FALSE) {
        int y = 0;
        int height = 0;
        gtk_text_view_get_line_yrange(view_, &line, &y, &height);
        if (height == 0) {
            return false;
        }
        above -= height;
    }
    return true;
}

int TypewriterScroll::wanted_space() const {
    const int half = static_cast<int>(gtk_adjustment_get_page_size(scroll_) / 2.0);
    return (half / kSpaceStep + 1) * kSpaceStep;
}

} // namespace vermilion::ui
