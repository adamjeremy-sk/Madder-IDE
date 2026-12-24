// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The saves of a document's page: the check of the file before, the save, and the new baseline.

#include <functional>
#include <memory>
#include <optional>
#include <utility>

#include "core/saved_check.h"
#include "ui/editor_page.h"
#include "ui/file_inspector.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

// A page with a baseline checks the file itself, because the saver is always told to ignore
// GtkSourceView's own check: the file's time and size are read off the main loop and compared
// with the baseline, and the save ends with ChangedOnDisk and nothing written when they differ.
// A file that is gone is not a change (the save writes it again), and an unreadable file state
// is not a change either (the save then fails or succeeds on its own terms).
void EditorPage::save(const std::string& path, const TextFormat& format, bool overwrite_changes) {
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view_), FALSE);
    if (syncing_ || !needs_baseline_check(baseline_, path, overwrite_changes)) {
        begin_save(path, format);
        return;
    }
    checking_ = true;
    inspect_file(path, false,
                 [this, ticket = guard_.ticket(), path, format](const FileInspection& inspection) {
                     if (gtkx::AsyncGuard<EditorPage>::take(ticket) == nullptr) {
                         return;
                     }
                     checking_ = false;
                     if (baseline_ && inspection.readable &&
                         changed_since_baseline(*baseline_, inspection.disk)) {
                         end_save(DocumentSaver::Outcome::ChangedOnDisk, std::string());
                         return;
                     }
                     begin_save(path, format);
                 });
}

// An untitled page gets its source file here; the saver gives it the location after the save.
void EditorPage::begin_save(const std::string& path, const TextFormat& format) {
    saved_format_ = format;
    if (!file_) {
        file_ = gtkx::ObjectPtr<GtkSourceFile>::adopt(gtk_source_file_new());
    }
    auto target = gtkx::ObjectPtr<GFile>::adopt(g_file_new_for_path(path.c_str()));
    // GtkSourceView's own changed-on-disk check is never used: the page checks the baseline.
    saver_ = std::make_unique<DocumentSaver>(
        buffer_, file_.get(), target.get(), format, true,
        DocumentSaver::Callbacks{[this](int percent) { callbacks_.save_progress(percent); },
                                 [this](DocumentSaver::Outcome outcome, const std::string& error) {
                                     on_saved(outcome, error);
                                 }});
}

// The location is borrowed. The text is copied for the worker, which reads the file back while
// the page stays usable; the scope drops the answer when the page goes.
void EditorPage::sync_baseline(std::function<void(std::optional<std::int64_t>)> callback) {
    GFile* location = file_ ? gtk_source_file_get_location(file_.get()) : nullptr; // borrowed
    char* raw = location != nullptr ? g_file_get_path(location) : nullptr;
    if (raw == nullptr) {
        baseline_.reset();
        callback(std::nullopt);
        return;
    }
    std::string path(raw);
    g_free(raw);
    syncing_ = true;
    checks_.run<SavedCheck>(
        [path, saved = text(), format = saved_format_](const CancelCheck& /*cancelled*/) {
            return check_saved_file(path, saved, format);
        },
        [this, path, callback = std::move(callback)](SavedCheck check) {
            syncing_ = false;
            if (!check.readable) {
                baseline_.reset();
                callback(std::nullopt);
                return;
            }
            if (!check.same) {
                baseline_ = Baseline{path, FileStamp{}};
                callback(std::nullopt);
                return;
            }
            baseline_ = Baseline{path, check.stamp};
            callback(check.stamp.mtime_us);
        },
        BackgroundPriority::Normal);
}

// Runs from the saver's own callback, which allows destroying the saver here.
void EditorPage::on_saved(DocumentSaver::Outcome outcome, const std::string& error) {
    saver_.reset();
    if (outcome == DocumentSaver::Outcome::Saved) {
        baseline_.reset();
    }
    end_save(outcome, error);
}

// Saving is never started for a read-only page, so the page is editable again afterwards. The
// page's callback runs last, because it may destroy the page.
void EditorPage::end_save(DocumentSaver::Outcome outcome, const std::string& error) {
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view_), TRUE);
    std::function<void(DocumentSaver::Outcome, const std::string&)> saved = callbacks_.saved;
    saved(outcome, error);
}

} // namespace vermilion::ui
