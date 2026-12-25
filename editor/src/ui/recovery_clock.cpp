// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The real clock and timer of crash recovery: GLib's.

#include "ui/recovery_clock.h"

namespace vermilion::ui {

gint64 RecoveryClock::now_us() const {
    return g_get_monotonic_time();
}

guint RecoveryClock::start(guint delay_ms, GSourceFunc on_timer, gpointer data,
                           GDestroyNotify free_data) {
    return g_timeout_add_full(G_PRIORITY_DEFAULT_IDLE, delay_ms, on_timer, data, free_data);
}

void RecoveryClock::stop(guint timer) {
    g_source_remove(timer);
}

} // namespace vermilion::ui
