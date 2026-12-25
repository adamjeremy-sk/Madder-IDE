// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The language of a text from its file's base name and the content type of that name.

#include "ui/source_language.h"

#include <gio/gio.h>

#include <memory>

namespace vermilion::ui {

GtkSourceLanguage* guess_source_language(const std::string& file) {
    if (file.empty()) {
        return nullptr;
    }
    auto name =
        std::unique_ptr<gchar, decltype(&g_free)>(g_path_get_basename(file.c_str()), &g_free);
    gboolean uncertain = FALSE; // GtkSourceView takes an uncertain type as well
    auto type = std::unique_ptr<gchar, decltype(&g_free)>(
        g_content_type_guess(name.get(), nullptr, 0, &uncertain), &g_free);
    return gtk_source_language_manager_guess_language(gtk_source_language_manager_get_default(),
                                                      name.get(), type.get());
}

} // namespace vermilion::ui
