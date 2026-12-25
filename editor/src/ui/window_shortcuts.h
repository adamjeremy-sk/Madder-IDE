// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The keyboard shortcuts of the main window, as the manual's topic Shortcuts lists them.

#pragma once

#include <gtk/gtk.h>

namespace vermilion::ui {

// Sets the shortcuts on app: one gtk_application_set_accels_for_action for every window action
// that has a key ("win." prefix). Needs no display. Call once, before the first window is created.
// GTK opens its Inspector, a tool for developers, with Ctrl+Shift+D as with Ctrl+Shift+I, and did
// so where Rearview Diff could not take the key: without a last tab, and in every other window.
// Ctrl+Shift+D does nothing there now; Ctrl+Shift+I still opens the Inspector.
void set_shortcuts(GtkApplication* app);

} // namespace vermilion::ui
