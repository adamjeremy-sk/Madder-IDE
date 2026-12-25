// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Waits, in the display tests, until a widget has stopped changing: its size, its text and where it
// is scrolled to stay the same from one painted frame to the next (LB-21, LB-43).

#pragma once

#include <gtk/gtk.h>

#include <utility>
#include <vector>

namespace still_frames {

// The numbers that must stop changing.
using Numbers = std::vector<double>;

// What a scrollable widget shows: its size, and the value, the end and the page of its adjustments.
inline Numbers numbers_of(GtkScrollable* scrollable) {
    GtkWidget* widget = GTK_WIDGET(scrollable);
    Numbers numbers = {static_cast<double>(gtk_widget_get_width(widget)),
                       static_cast<double>(gtk_widget_get_height(widget))};
    for (GtkAdjustment* adjustment :
         {gtk_scrollable_get_hadjustment(scrollable), gtk_scrollable_get_vadjustment(scrollable)}) {
        if (adjustment != nullptr) {
            numbers.push_back(gtk_adjustment_get_value(adjustment));
            numbers.push_back(gtk_adjustment_get_upper(adjustment));
            numbers.push_back(gtk_adjustment_get_page_size(adjustment));
        }
    }
    return numbers;
}

// Runs the main loop until `read()` gives the same numbers in `frames` painted frames of `widget`'s
// window one after the other, for at most ten seconds; returns whether it got there. A scroll
// animation of GTK moves in every frame until it ends, however slow the frames are on a busy
// computer, so this waits for its end and a fixed time does not. Before each frame that counts, the
// main loop has had nothing better to do: GTK measures a text's lines only then.
template <typename Read>
bool wait_still(GtkWidget* widget, Read read, int frames = 4) {
    const gint64 end = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    const auto too_late = [end] { return g_get_monotonic_time() > end; };
    while (!(gtk_widget_get_mapped(widget) && gtk_widget_get_width(widget) > 0) && !too_late()) {
        g_main_context_iteration(nullptr, FALSE);
    }
    GdkFrameClock* clock = gtk_widget_get_frame_clock(widget); // borrowed
    if (clock == nullptr) {
        return false;
    }
    g_object_ref(clock);
    gdk_frame_clock_begin_updating(clock); // it ticks although nothing changes
    int still = 0;
    Numbers last;
    bool idle = false;
    const GSourceFunc set_idle = [](gpointer data) -> gboolean {
        *static_cast<bool*>(data) = true;
        return G_SOURCE_REMOVE;
    };
    guint source = g_idle_add_full(G_PRIORITY_LOW, set_idle, &idle, nullptr);
    gint64 counted = gdk_frame_clock_get_frame_counter(clock);
    while (still < frames && !too_late()) {
        g_main_context_iteration(nullptr, FALSE);
        const gint64 now = gdk_frame_clock_get_frame_counter(clock);
        if (now == counted || !idle) {
            continue;
        }
        counted = now;
        idle = false;
        source = g_idle_add_full(G_PRIORITY_LOW, set_idle, &idle, nullptr);
        Numbers numbers = read();
        still = numbers == last ? still + 1 : 0;
        last = std::move(numbers);
    }
    if (!idle) {
        g_source_remove(source);
    }
    gdk_frame_clock_end_updating(clock);
    g_object_unref(clock);
    return still >= frames;
}

} // namespace still_frames
