// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A timer that fires once: a timeout source of the main loop.

#include "apps/vermilion-guard/one_shot.h"

#include <glib.h>

#include <algorithm>
#include <utility>

namespace vermilion {

OneShot::~OneShot() {
    cancel();
}

void OneShot::start(int ms, std::function<void()> due) {
    cancel();
    due_ = std::move(due);
    source_ = g_timeout_source_new(static_cast<guint>(std::max(ms, 0)));
    g_source_set_callback(
        source_,
        [](gpointer data) -> gboolean {
            auto* self = static_cast<OneShot*>(data);
            const std::function<void()> due = std::move(self->due_);
            self->cancel();
            due(); // last: it may start the timer again or destroy it
            return G_SOURCE_REMOVE;
        },
        this, nullptr);
    g_source_attach(source_, g_main_context_get_thread_default());
}

void OneShot::cancel() {
    if (source_ != nullptr) {
        g_source_destroy(source_);
        g_source_unref(source_);
        source_ = nullptr;
    }
    due_ = nullptr;
}

} // namespace vermilion
