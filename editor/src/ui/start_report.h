// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The start-up lines of an editor program: the first frame of its window, the
// first idle moment of the main loop after it, and the moment the manual is ready; the warm-ups
// start after that idle moment.

#pragma once

#include <glib.h>
#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "ui/gtkx/signal.h"
#include "ui/manual_library.h"

namespace vermilion::ui {

// Writes three lines while a program starts, each made by start_line (core/start_timing.h) with
// the age that the clock gives at that moment, and each at most once:
// - "first frame": the first time the window's frame clock has painted (its "after-paint") after
//   the report was made. A window that is not realized yet is watched from its "realize" on.
// - "idle": the first time after that frame that the main loop has nothing more urgent to do
//   (G_PRIORITY_DEFAULT_IDLE): from then on a key press is handled at once ("typing works").
//   Right after this line the report calls `after_idle` once: the program starts its warm-ups
//   there, so that they never come before the window is seen.
// - "manual ready": when the manual becomes ready (ManualLibrary::on_ready); nothing when it is
//   ready already when the report is made.
// The window may be destroyed first: then no frame line is written, and no idle line and no call
// of `after_idle` either when the frame had not come.
class StartReport {
public:
    // Where a line goes: logging::debug in the program, a list in the tests.
    using Sink = std::function<void(const std::string& line)>;
    // How long ago the process started, or nothing: process_age_ms in the program.
    using Clock = std::function<std::optional<std::int64_t>()>;
    // Called once, right after the idle line; may be empty.
    using AfterIdle = std::function<void()>;

    // `window` and `manual` are borrowed; the manual must outlive the report.
    StartReport(GtkWindow* window, ManualLibrary& manual, Sink sink, Clock clock,
                AfterIdle after_idle);
    // Nothing is written or called after this: the waiting idle moment is removed, the signals
    // disconnected.
    ~StartReport();

    StartReport(const StartReport&) = delete;
    StartReport& operator=(const StartReport&) = delete;

private:
    // Connects to the frame clock of `widget`, which is realized.
    void watch_frames(GtkWidget* widget);
    void on_first_frame();
    static gboolean on_idle(gpointer data);
    // Hands start_line(what, the clock's age now) to the sink.
    void write(const char* what);

    Sink sink_;
    Clock clock_;
    AfterIdle after_idle_;
    gtkx::SignalConnection realized_;    // the window's "realize", until it comes
    gtkx::SignalConnection after_paint_; // the frame clock's "after-paint", until the first
    guint idle_source_ = 0;              // the waiting idle moment, or 0
    ManualLibrary::Wait manual_ready_;   // empty when the manual was ready already
};

} // namespace vermilion::ui
