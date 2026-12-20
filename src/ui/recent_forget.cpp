// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Keeps files out of GTK's list of recent files for the rest of the run.

#include "ui/recent_forget.h"

#include <gtk/gtk.h>

#include <set>

#include "ui/gtkx/signal.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

namespace {

// The URIs kept out of the list, and whether the list's "changed" is watched yet.
struct Forgotten {
    std::set<std::string> uris;
    bool watching = false;
};

Forgotten& forgotten() {
    static Forgotten kept;
    return kept;
}

// Only an entry that is there is removed, so the change this makes cannot come back here forever.
// It is looked up rather than asked about (has_item), which GTK refuses with a critical warning
// while the list has never held an entry.
void remove_forgotten(GtkRecentManager* manager) {
    for (const std::string& uri : forgotten().uris) {
        GtkRecentInfo* info = gtk_recent_manager_lookup_item(manager, uri.c_str(), nullptr);
        if (info != nullptr) {
            gtk_recent_info_unref(info);
            gtk_recent_manager_remove_item(manager, uri.c_str(), nullptr);
        }
    }
}

} // namespace

// The default manager lives until the program ends, so its handler stays connected (detach()).
void forget_recent_file(const std::string& path) {
    std::string uri = gtkx::take_string(g_filename_to_uri(path.c_str(), nullptr, nullptr));
    if (uri.empty()) {
        return;
    }
    GtkRecentManager* manager = gtk_recent_manager_get_default(); // borrowed
    forgotten().uris.insert(std::move(uri));
    if (!forgotten().watching) {
        forgotten().watching = true;
        gtkx::connect<void(GtkRecentManager*)>(manager, "changed", &remove_forgotten).detach();
    }
    remove_forgotten(manager);
}

} // namespace vermilion::ui
