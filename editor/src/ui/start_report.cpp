// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Writes the start-up lines (the first frame, the idle moment after it, the manual ready) and
// calls the program's warm-ups after the idle moment.

#include "ui/start_report.h"

#include <utility>

#include "core/start_timing.h"

namespace vermilion::ui {

StartReport::StartReport(GtkWindow* window, ManualLibrary& manual, Sink sink, Clock clock,
                         AfterIdle after_idle)
    : sink_(std::move(sink)), clock_(std::move(clock)), after_idle_(std::move(after_idle)) {
    if (gtk_widget_get_realized(GTK_WIDGET(window))) {
        watch_frames(GTK_WIDGET(window));
    } else {
        realized_ = gtkx::connect<void(GtkWidget*)>(GTK_WIDGET(window), "realize",
                                                    [this](GtkWidget* widget) {
                                                        realized_.disconnect();
                                                        watch_frames(widget);
                                                    });
    }
    if (!manual.ready()) {
        manual_ready_ = manual.on_ready([this] { write("manual ready"); });
    }
}

StartReport::~StartReport() {
    if (idle_source_ != 0) {
        g_source_remove(idle_source_);
    }
}

void StartReport::watch_frames(GtkWidget* widget) {
    GdkFrameClock* frame_clock = gtk_widget_get_frame_clock(widget);
    if (frame_clock == nullptr) {
        return;
    }
    after_paint_ = gtkx::connect<void(GdkFrameClock*)>(
        frame_clock, "after-paint", [this](GdkFrameClock*) { on_first_frame(); });
}

void StartReport::on_first_frame() {
    after_paint_.disconnect();
    write("first frame");
    idle_source_ = g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, &StartReport::on_idle, this, nullptr);
}

gboolean StartReport::on_idle(gpointer data) {
    StartReport* report = static_cast<StartReport*>(data);
    report->idle_source_ = 0;
    report->write("idle");
    if (report->after_idle_) {
        report->after_idle_();
    }
    return G_SOURCE_REMOVE;
}

void StartReport::write(const char* what) {
    sink_(start_line(what, clock_()));
}

} // namespace vermilion::ui
