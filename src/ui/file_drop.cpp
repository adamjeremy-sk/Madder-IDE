// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The drop target of the window: files go to the callbacks, everything else goes on to the text.

#include "ui/file_drop.h"

#include <cstddef>
#include <memory>
#include <utility>

#include "core/open_messages.h"
#include "core/translate.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

namespace {

// Whether every file of the list is an address on the web.
bool only_links(GSList* files) {
    for (GSList* at = files; at != nullptr; at = at->next) {
        auto* file = static_cast<GFile*>(at->data); // borrowed
        if (g_file_has_uri_scheme(file, "http") == FALSE &&
            g_file_has_uri_scheme(file, "https") == FALSE) {
            return false;
        }
    }
    return true;
}

// A list whose files are borrowed.
using Files = std::unique_ptr<GSList, decltype(&g_slist_free)>;

// The files of a dropped value; null when there are none, or only links.
Files files_of(const GValue* value) {
    Files files(nullptr, &g_slist_free);
    if (value != nullptr && G_VALUE_HOLDS(value, GDK_TYPE_FILE_LIST)) {
        files.reset(gdk_file_list_get_files(static_cast<GdkFileList*>(g_value_get_boxed(value))));
    }
    if (files && only_links(files.get())) {
        files.reset();
    }
    return files;
}

} // namespace

// The value is loaded as soon as the pointer comes over the window, so that a link can be given up
// before it is dropped: only then does GTK offer it to the text view.
FileDrop::FileDrop(GtkWidget* widget, Callbacks callbacks)
    : target_(gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY)),
      callbacks_(std::move(callbacks)) {
    gtk_drop_target_set_preload(target_, TRUE);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(target_), GTK_PHASE_CAPTURE);
    looked_ = gtkx::connect<void(GtkDropTarget*, GParamSpec*)>(
        target_, "notify::value", [](GtkDropTarget* target, GParamSpec*) {
            const GValue* value = gtk_drop_target_get_value(target); // borrowed
            if (value != nullptr && !files_of(value)) {
                gtk_drop_target_reject(target);
            }
        });
    dropped_ = gtkx::connect<gboolean(GtkDropTarget*, const GValue*, double, double)>(
        target_, "drop", [this](GtkDropTarget*, const GValue* value, double, double) -> gboolean {
            return take(value) ? TRUE : FALSE;
        });
    gtk_widget_add_controller(widget, GTK_EVENT_CONTROLLER(target_)); // takes the reference
}

// The controller stays with its widget, which may be gone by now, and takes nothing any more.
FileDrop::~FileDrop() = default;

bool FileDrop::take(const GValue* value) {
    const Files files = files_of(value);
    if (!files) {
        return false;
    }
    std::vector<std::string> paths;
    std::string elsewhere; // the name of the first that is not on this computer
    std::size_t others = 0;
    for (GSList* at = files.get(); at != nullptr; at = at->next) {
        auto* file = static_cast<GFile*>(at->data); // borrowed
        std::string path = gtkx::take_string(g_file_get_path(file));
        if (!path.empty()) {
            paths.push_back(std::move(path));
        } else if (elsewhere.empty()) {
            elsewhere = gtkx::take_string(g_file_get_parse_name(file));
        } else {
            ++others;
        }
    }
    if (!paths.empty()) {
        callbacks_.open(paths);
    }
    if (!elsewhere.empty()) {
        const char* text = others > 0
                               ? tr_count("Could not open “{title}” and {count} more",
                                          "Could not open “{title}” and {count} more", others)
                               : tr("Could not open “{title}”");
        callbacks_.error(fill(text, {{"title", elsewhere}, {"count", std::to_string(others)}}),
                         tr("Only files on this computer can be opened."));
    }
    return true;
}

} // namespace vermilion::ui
