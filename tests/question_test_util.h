// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the tests of the question window use to look into it and to answer it as a user would.

#pragma once

#include <gtk/gtk.h>

#include <string>
#include <vector>

#include "ui/question_window.h"

namespace question_test {

// Every widget of type `type` under `root` (itself included), depth first, in child order.
inline void collect(GtkWidget* root, GType type, std::vector<GtkWidget*>& found) {
    if (G_TYPE_CHECK_INSTANCE_TYPE(root, type)) {
        found.push_back(root);
    }
    for (GtkWidget* child = gtk_widget_get_first_child(root); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        collect(child, type, found);
    }
}

inline std::vector<GtkWidget*> all_of(GtkWindow* window, GType type) {
    std::vector<GtkWidget*> found;
    collect(GTK_WIDGET(window), type, found);
    return found;
}

// The question's buttons, left to right (a check box is a GtkCheckButton, not a GtkButton).
inline std::vector<GtkWidget*> buttons_of(GtkWindow* window) {
    return all_of(window, GTK_TYPE_BUTTON);
}

inline std::vector<std::string> labels_of(GtkWindow* window) {
    std::vector<std::string> labels;
    for (GtkWidget* button : buttons_of(window)) {
        labels.push_back(gtk_button_get_label(GTK_BUTTON(button)));
    }
    return labels;
}

// Sends Escape to the window's own key controller, as a key press would; true when it was taken.
inline bool press_escape(GtkWindow* window) {
    GListModel* all = gtk_widget_observe_controllers(GTK_WIDGET(window));
    gboolean handled = FALSE;
    for (guint i = 0; i < g_list_model_get_n_items(all); ++i) {
        gpointer item = g_list_model_get_item(all, i);
        const char* name = gtk_event_controller_get_name(GTK_EVENT_CONTROLLER(item));
        if (name != nullptr && std::string(name) == vermilion::ui::kQuestionKeys) {
            g_signal_emit_by_name(item, "key-pressed", GDK_KEY_Escape, 0u,
                                  static_cast<GdkModifierType>(0), &handled);
        }
        g_object_unref(item);
    }
    g_object_unref(all);
    return handled != FALSE;
}

// True while `window` is one of the application's windows (a reference is held on it by the
// caller, so its address is not reused).
inline bool is_shown(GtkWindow* window) {
    GListModel* all = gtk_window_get_toplevels();
    bool found = false;
    for (guint i = 0; i < g_list_model_get_n_items(all); ++i) {
        gpointer item = g_list_model_get_item(all, i);
        found = found || item == window;
        g_object_unref(item);
    }
    return found;
}

// The question window over `parent`: the newest of the application's windows that is transient
// for it, or null.
inline GtkWindow* question_over(GtkWindow* parent) {
    GListModel* all = gtk_window_get_toplevels();
    GtkWindow* found = nullptr;
    for (guint i = 0; i < g_list_model_get_n_items(all); ++i) {
        gpointer item = g_list_model_get_item(all, i);
        if (gtk_window_get_transient_for(GTK_WINDOW(item)) == parent) {
            found = GTK_WINDOW(item);
        }
        g_object_unref(item);
    }
    return found;
}

} // namespace question_test
