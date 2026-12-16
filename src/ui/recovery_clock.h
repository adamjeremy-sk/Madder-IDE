// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The clock and the one timer behind crash recovery: GLib's, or a test's own.

#pragma once

#include <glib.h>

namespace vermilion::ui {

// What the RecoveryController asks for the time and for its timer. This class is the real one,
// GLib's monotonic clock and a source on the main loop; the tests derive one whose time they move
// forward themselves. Main thread only.
class RecoveryClock {
public:
    RecoveryClock() = default;
    virtual ~RecoveryClock() = default;

    RecoveryClock(const RecoveryClock&) = delete;
    RecoveryClock& operator=(const RecoveryClock&) = delete;

    // The time in microseconds, from any start; it never goes back.
    virtual gint64 now_us() const;

    // Calls on_timer(data) once from the main loop when delay_ms have passed, then
    // free_data(data). Returns the timer's number for stop(), never 0. on_timer returns
    // G_SOURCE_REMOVE.
    virtual guint start(guint delay_ms, GSourceFunc on_timer, gpointer data,
                        GDestroyNotify free_data);

    // Stops a timer that has not been called yet: only free_data(data) is called, at once.
    virtual void stop(guint timer);
};

} // namespace vermilion::ui
