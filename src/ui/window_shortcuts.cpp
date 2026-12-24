// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The shortcut table of the main window: which key starts which window action.

#include "ui/window_shortcuts.h"

namespace vermilion::ui {

namespace {

struct Shortcut {
    const char* action;
    const char* accels[4];
};

const Shortcut kShortcuts[] = {
    {"win.new-file", {"<Control>n", nullptr, nullptr}},
    {"win.open", {"<Control>o", nullptr, nullptr}},
    {"win.save", {"<Control>s", nullptr, nullptr}},
    {"win.save-as", {"<Control><Shift>s", nullptr, nullptr}},
    {"win.reload-from-disk", {"<Control>r", nullptr, nullptr}},
    {"win.compare-with-disk", {"<Control>d", nullptr, nullptr}},
    {"win.rearview-diff", {"<Control><Shift>d", nullptr, nullptr}},
    {"win.print", {"<Control>p", nullptr, nullptr}},
    {"win.print-preview", {"<Control><Shift>p", nullptr, nullptr}},
    {"win.close-tab", {"<Control>w", nullptr, nullptr}},
    {"win.quit", {"<Control>q", nullptr, nullptr}},
    {"win.undo", {"<Control>z", nullptr, nullptr}},
    {"win.redo", {"<Control>y", "<Control><Shift>z", nullptr}},
    {"win.cut", {"<Control>x", nullptr, nullptr}},
    {"win.copy", {"<Control>c", nullptr, nullptr}},
    {"win.paste", {"<Control>v", nullptr, nullptr}},
    {"win.select-all", {"<Control>a", nullptr, nullptr}},
    {"win.move-line-up", {"<Alt>Up", nullptr, nullptr}},
    {"win.move-line-down", {"<Alt>Down", nullptr, nullptr}},
    {"win.insert-page-break", {"<Control>Return", "<Control>KP_Enter", nullptr}},
    {"win.find", {"<Control>f", nullptr, nullptr}},
    {"win.find-next", {"F3", nullptr, nullptr}},
    {"win.find-previous", {"<Shift>F3", nullptr, nullptr}},
    {"win.replace", {"<Control>h", nullptr, nullptr}},
    {"win.go-to-line", {"<Control>g", nullptr, nullptr}},
    {"win.zoom-in", {"<Control>plus", "<Control>equal", "<Control>KP_Add", nullptr}},
    {"win.zoom-out", {"<Control>minus", "<Control>KP_Subtract", nullptr}},
    {"win.zoom-normal", {"<Control>0", "<Control>KP_0", nullptr}},
    {"win.next-tab", {"<Control>Page_Down", nullptr, nullptr}},
    {"win.previous-tab", {"<Control>Page_Up", nullptr, nullptr}},
    {"win.next-misspelt", {"F7", nullptr, nullptr}},
    {"win.previous-misspelt", {"<Shift>F7", nullptr, nullptr}},
    {"win.settings", {"<Control>comma", nullptr, nullptr}},
    {"win.help-index", {"F1", nullptr, nullptr}},
};

// Ctrl+Shift+D is the one of GTK's two keys that toggles.
gboolean on_enable_debugging(GtkWindow* window, gboolean toggle, gpointer) {
    if (toggle != FALSE) {
        g_signal_stop_emission_by_name(window, "enable-debugging");
    }
    return toggle; // TRUE: the key is taken
}

// Every window of the program comes to this list when it is made, GTK's own dialogs too.
void on_windows_changed(GListModel* windows, guint position, guint /*removed*/, guint added,
                        gpointer) {
    for (guint i = position; i < position + added; ++i) {
        gpointer window = g_list_model_get_item(windows, i); // full reference
        g_signal_connect(window, "enable-debugging", G_CALLBACK(on_enable_debugging), nullptr);
        g_object_unref(window);
    }
}

} // namespace

void set_shortcuts(GtkApplication* app) {
    g_signal_connect(gtk_window_get_toplevels(), "items-changed", G_CALLBACK(on_windows_changed),
                     nullptr);
    for (const Shortcut& shortcut : kShortcuts) {
        gtk_application_set_accels_for_action(app, shortcut.action, shortcut.accels);
    }
}

} // namespace vermilion::ui
