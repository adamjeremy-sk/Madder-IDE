// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lines of a file's open: its check at once, and its load when the
// window has painted its next frame.

#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "core/open_timing.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// Writes the two lines of every file that a new tab opens, made by core/open_timing.h:
// checked_line when the file's check has ended, and opened_line when the window has painted its
// next frame after the file's load and language.
class OpenReport {
public:
    // Where a line goes: logging::debug in the program, a list in the tests.
    using Sink = std::function<void(const std::string& line)>;
    // The monotonic clock in microseconds: g_get_monotonic_time in the program.
    using Clock = std::function<std::int64_t()>;

    // `window` is borrowed and must outlive the report.
    OpenReport(GtkWindow* window, Sink sink, Clock clock);

    OpenReport(const OpenReport&) = delete;
    OpenReport& operator=(const OpenReport&) = delete;

    // Writes checked_line(name, check_us) at once.
    void checked(const std::string& name, std::int64_t check_us);

    // A file's load and language have ended. Its line, opened_line(name, language, times, the
    // clock's time then), is written when the window's frame clock has next painted (its
    // "after-paint"); the report asks the frame clock for that frame, so it comes even when
    // nothing else on the screen changes. Loads that end before that frame share it: their lines
    // are written in the order the loads ended. A window that is not realized has no frame clock:
    // the line is then written at once, with the clock's time now.
    void opened(const std::string& name, const std::string& language, const LoadTimes& times);

private:
    // A load whose line waits for the next frame.
    struct Waiting {
        std::string name;
        std::string language;
        LoadTimes times;
    };

    void on_frame();

    GtkWindow* window_; // borrowed
    Sink sink_;
    Clock clock_;
    std::vector<Waiting> waiting_;       // in the order the loads ended
    gtkx::SignalConnection after_paint_; // the frame clock's "after-paint", while lines wait
};

} // namespace vermilion::ui
