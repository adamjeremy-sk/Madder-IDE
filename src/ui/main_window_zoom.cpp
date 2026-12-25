// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// MainWindow's zoom: View > Zoom In, Zoom Out and Normal Size, and Ctrl with the mouse wheel.

#include <gtk/gtk.h>

#include "core/translate.h"
#include "core/zoom.h"
#include "ui/font_style.h"
#include "ui/gtkx/signal.h"
#include "ui/main_window.h"

namespace vermilion::ui {

void MainWindow::start_zoom() {
    GtkEventController* wheel =
        gtk_event_controller_scroll_new(static_cast<GtkEventControllerScrollFlags>(
            GTK_EVENT_CONTROLLER_SCROLL_VERTICAL | GTK_EVENT_CONTROLLER_SCROLL_DISCRETE));
    // Before the text's own scrolling sees it.
    gtk_event_controller_set_propagation_phase(wheel, GTK_PHASE_CAPTURE);
    zoom_wheel_ = gtkx::connect<gboolean(GtkEventControllerScroll*, double, double)>(
        wheel, "scroll", [this](GtkEventControllerScroll* self, double, double dy) -> gboolean {
            const GdkModifierType keys =
                gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(self));
            if ((keys & GDK_CONTROL_MASK) == 0) {
                return FALSE;
            }
            if (dy < 0) {
                zoom_in();
            } else if (dy > 0) {
                zoom_out();
            }
            return TRUE;
        });
    gtk_widget_add_controller(tabs_.widget(), wheel); // the tabs own it
}

void MainWindow::zoom_in() {
    if (font_style_ != nullptr) {
        set_zoom(vermilion::zoom_in(font_style_->zoom()));
    }
}

void MainWindow::zoom_out() {
    if (font_style_ != nullptr) {
        set_zoom(vermilion::zoom_out(font_style_->zoom()));
    }
}

void MainWindow::zoom_normal() {
    if (font_style_ != nullptr) {
        set_zoom(kZoomNormal);
    }
}

void MainWindow::set_zoom(int percent) {
    font_style_->set_zoom(percent);
    diff_.font_changed();
    status_.show_message(fill(tr("Zoom: {percent}%"), {{"percent", std::to_string(percent)}}));
}

} // namespace vermilion::ui
