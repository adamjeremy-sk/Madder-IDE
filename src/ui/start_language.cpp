// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Finds the translations beside the program and starts them.

#include "ui/start_language.h"

#include <glib.h>

#include <string>

#include "core/editor_settings.h"
#include "core/settings_file.h"
#include "core/translate.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

std::string translations_folder(const std::string& program) {
    g_autofree char* bin = g_path_get_dirname(program.c_str());
    g_autofree char* prefix = g_path_get_dirname(bin);
    g_autofree char* folder = g_build_filename(prefix, "share", "locale", nullptr);
    return g_file_test(folder, G_FILE_TEST_IS_DIR) != FALSE ? folder : VERMILION_LOCALE_DIR;
}

void start_language() {
    SettingsFile file(SettingsFile::default_path());
    file.load();
    const std::string program = gtkx::take_string(g_file_read_link("/proc/self/exe", nullptr));
    start_translations(translations_folder(program), load_settings(file).language);
}

} // namespace vermilion::ui
