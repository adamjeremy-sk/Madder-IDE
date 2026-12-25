// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Save As once a name is chosen: the look at the name off the main loop, the refusal of a name
// inside an encrypted project or shown by another tab, then the save.

#include <utility>

#include "core/encrypted_messages.h"
#include "core/save_messages.h"
#include "ui/gtkx/string.h"
#include "ui/recent_forget.h"
#include "ui/save_controller.h"

namespace vermilion::ui {

void SaveController::save_to(DocumentId id, const std::string& path,
                             std::function<void(bool)> done) {
    looks_.run<PathLook>(
        [path, looker = looker_](const CancelCheck&) { return looker(path); },
        [this, id, path, done](PathLook look) { save_looked(id, path, look, done); },
        BackgroundPriority::Normal);
}

// Another tab may have taken the name while the look ran, so it is asked only now; a document
// that closed meanwhile is not saved (start).
void SaveController::save_looked(DocumentId id, const std::string& path, const PathLook& look,
                                 std::function<void(bool)> done) {
    if (look.place) {
        forget_recent_file(path);
        const OpenQuestion refusal = encrypted_save_refusal(
            gtkx::take_string(g_filename_display_basename(path.c_str())), look.place->digits);
        callbacks_.message(refusal.message + ".");
        callbacks_.error(refusal.message, refusal.detail);
        if (done) {
            done(false);
        }
        return;
    }
    // A name that a save gives another document counts before that save has ended.
    const DocumentRecord* other = list_.find_by_path(path);
    for (const auto& [saving, pending] : pending_) {
        if (saving != id && pending.path == path && list_.find(saving) != nullptr) {
            other = list_.find(saving);
        }
    }
    if (other != nullptr && other->id != id) {
        const OpenQuestion problem = already_open_error(other->title);
        callbacks_.error(problem.message, problem.detail);
        if (done) {
            done(false);
        }
        return;
    }
    const DocumentRecord* record = list_.find(id);
    if (record != nullptr && record->path == path) {
        save(id, std::move(done)); // its own file: what a save asks is asked
        return;
    }
    start(id, path, false, std::move(done));
}

} // namespace vermilion::ui
