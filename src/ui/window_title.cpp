// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The name the program's windows show and their titles, from GLib's application name.

#include "ui/window_title.h"

#include <glib.h>

#include <string>

#include "core/editor_program.h"
#include "core/recovery_store.h"

namespace vermilion::ui {

const char* shown_name() {
    const char* name = g_get_application_name();
    if (name != nullptr) {
        return name;
    }
    return program_name(RecoveryProgram::Light);
}

std::string window_title(std::string_view what) {
    std::string title = shown_name();
    if (!what.empty()) {
        title += ' ';
        title += what;
    }
    return title;
}

} // namespace vermilion::ui
