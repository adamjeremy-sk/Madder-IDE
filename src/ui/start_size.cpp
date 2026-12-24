// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The sizes that windows open at, from the screens.

#include "ui/start_size.h"

#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

namespace {

// What the frame of the window manager and a panel take of a screen, about, in pixels: GTK tells
// neither.
constexpr int kFrameWidth = 16;
constexpr int kFrameHeight = 80;

std::vector<WindowSize> without_frames(std::vector<WindowSize> screens) {
    for (WindowSize& screen : screens) {
        screen.width -= kFrameWidth;
        screen.height -= kFrameHeight;
    }
    return screens;
}

} // namespace

std::vector<WindowSize> screen_sizes(GdkDisplay* display) {
    std::vector<WindowSize> sizes;
    if (display == nullptr) {
        return sizes;
    }
    GListModel* monitors = gdk_display_get_monitors(display); // borrowed
    const guint count = g_list_model_get_n_items(monitors);
    for (guint i = 0; i < count; ++i) {
        auto monitor =
            gtkx::ObjectPtr<GdkMonitor>::adopt(GDK_MONITOR(g_list_model_get_item(monitors, i)));
        GdkRectangle geometry{};
        gdk_monitor_get_geometry(monitor.get(), &geometry);
        sizes.push_back(WindowSize{geometry.width, geometry.height});
    }
    return sizes;
}

void apply_start_size(GtkWindow* window, const EditorSettings& settings,
                      const std::vector<WindowSize>& screens) {
    const WindowSize fitted =
        fit_window_size(WindowSize{settings.window_width, settings.window_height}, screens);
    gtk_window_set_default_size(window, fitted.width, fitted.height);
    if (settings.start_maximized) {
        gtk_window_maximize(window);
    }
}

std::vector<WindowSize> rooms_for(GtkWindow* window) {
    GdkDisplay* display = gtk_widget_get_display(GTK_WIDGET(window)); // borrowed
    GtkWindow* parent = gtk_window_get_transient_for(window);         // borrowed
    GdkSurface* surface =                                             // borrowed
        parent != nullptr ? gtk_native_get_surface(GTK_NATIVE(parent)) : nullptr;
    GdkMonitor* monitor = // borrowed
        surface != nullptr ? gdk_display_get_monitor_at_surface(display, surface) : nullptr;
    if (monitor == nullptr) {
        return without_frames(screen_sizes(display));
    }
    GdkRectangle area;
    gdk_monitor_get_geometry(monitor, &area);
    return without_frames({WindowSize{area.width, area.height}});
}

} // namespace vermilion::ui
