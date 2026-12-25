// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Writes the lines of a file's open: the check at once, the load at the window's next frame.

#include "ui/open_report.h"

#include <utility>

namespace vermilion::ui {

OpenReport::OpenReport(GtkWindow* window, Sink sink, Clock clock)
    : window_(window), sink_(std::move(sink)), clock_(std::move(clock)) {}

void OpenReport::checked(const std::string& name, std::int64_t check_us) {
    sink_(checked_line(name, check_us));
}

void OpenReport::opened(const std::string& name, const std::string& language,
                        const LoadTimes& times) {
    GdkFrameClock* frame_clock = gtk_widget_get_frame_clock(GTK_WIDGET(window_)); // borrowed
    if (frame_clock == nullptr) {
        sink_(opened_line(name, language, times, clock_()));
        return;
    }
    waiting_.push_back(Waiting{name, language, times});
    if (!after_paint_) {
        after_paint_ = gtkx::connect<void(GdkFrameClock*)>(frame_clock, "after-paint",
                                                           [this](GdkFrameClock*) { on_frame(); });
    }
    gdk_frame_clock_request_phase(frame_clock, GDK_FRAME_CLOCK_PHASE_PAINT);
}

void OpenReport::on_frame() {
    after_paint_.disconnect();
    const std::int64_t shown_us = clock_();
    std::vector<Waiting> lines = std::move(waiting_);
    waiting_.clear();
    for (const Waiting& line : lines) {
        sink_(opened_line(line.name, line.language, line.times, shown_us));
    }
}

} // namespace vermilion::ui
