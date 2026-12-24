// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The parts of DocumentTabs that answer its editor pages: edits, and the progress and end of
// their loads and saves.

#include "ui/document_tabs.h"

#include <string>

#include "core/open_messages.h"
#include "core/save_messages.h"
#include "core/translate.h"
#include "ui/document_tabs_page.h"

namespace vermilion::ui {

void DocumentTabs::on_modified(DocumentId id, bool modified) {
    Page* page = find_page(id);
    if (page == nullptr) {
        return;
    }
    list_.set_modified(id, modified);
    if (observer_ != nullptr) {
        observer_->document_modified(id, modified);
    }
    refresh_label(*page);
    callbacks_.changed();
}

void DocumentTabs::on_load_progress(DocumentId id, int percent) {
    const DocumentRecord* record = list_.find(id);
    if (record != nullptr) {
        callbacks_.message(loading_message(record->title, percent));
    }
}

// A failed load closes its tab; a load with bytes that cannot be shown leaves it read-only. Every
// load is of checked bytes and brings its baseline (F1), which is reported at the end without
// reading the file.
void DocumentTabs::on_loaded(DocumentId id, DocumentLoader::Outcome outcome,
                             const std::string& error) {
    Page* page = find_page(id);
    const DocumentRecord* record = list_.find(id);
    if (page == nullptr || record == nullptr) {
        return;
    }
    const bool first_load = page->first_load;
    page->first_load = false;
    if (outcome == DocumentLoader::Outcome::Failed) {
        std::string title = record->title;
        close(id);
        callbacks_.message(fill(tr("Could not open “{title}”."), {{"title", title}}));
        callbacks_.load_failed(fill(tr("Could not open “{title}”"), {{"title", title}}), error);
        return;
    }
    if (outcome == DocumentLoader::Outcome::LoadedWithInvalidBytes) {
        list_.set_read_only(id, true);
    }
    // The byte-order mark is whatever the loaded text starts with (also after Reopen as).
    TextFormat format = record->format;
    format.bom = page->editor.starts_with_bom();
    list_.set_format(id, format, record->mixed_line_endings);
    page->editor.finish_load(record->path, record->read_only);
    list_.set_modified(id, false);
    refresh_label(*page);
    std::string line = loaded_message(*record);
    auto pending = reloads_.find(id);
    if (pending != reloads_.end()) {
        page->editor.restore_view_position(pending->second.view);
        line = pending->second.message;
        reloads_.erase(pending);
    }
    callbacks_.message(line);
    if (first_load && callbacks_.opened) {
        callbacks_.opened(id);
    }
    callbacks_.changed();
    report_baseline(id);
}

void DocumentTabs::on_save_progress(DocumentId id, int percent) {
    const DocumentRecord* record = list_.find(id);
    if (record != nullptr) {
        callbacks_.message(saving_message(record->title, percent));
    }
}

// The length is read here, once per edit: the buffer keeps its character count.
void DocumentTabs::on_edited(DocumentId id) {
    Page* page = find_page(id);
    if (page != nullptr && observer_ != nullptr) {
        observer_->document_edited(id, page->editor.char_count());
    }
}

// Runs inside the page's own save callback, so the page still exists. The receiver of the save is
// told before anyone looks at the file. A save that went wrong leaves the document as it was:
// edited, with its recovery copy.
void DocumentTabs::on_saved(DocumentId id, DocumentSaver::Outcome outcome,
                            const std::string& error) {
    if (outcome == DocumentSaver::Outcome::Saved || outcome == DocumentSaver::Outcome::NotKept) {
        // The file is written again, so it is no longer gone.
        list_.set_deleted_on_disk(id, false);
    }
    if (outcome == DocumentSaver::Outcome::Saved && observer_ != nullptr) {
        observer_->document_saved(id);
        const DocumentRecord* record = list_.find(id);
        if (record != nullptr && record->modified) {
            on_edited(id); // typed while the file was read back: it needs a copy of its own
        }
    }
    callbacks_.saved(id, outcome, error);
    if (outcome != DocumentSaver::Outcome::ChangedOnDisk) {
        report_baseline(id);
    } else if (callbacks_.settled) {
        callbacks_.settled(id);
    }
}

// The page reports the time of the baseline that its load or its save brought; nothing is reported
// for a page that is gone. A save that brought none (its file is not read back yet, or cannot be)
// has no time.
void DocumentTabs::report_baseline(DocumentId id) {
    const Page* page = find_page(id);
    if (page == nullptr) {
        return;
    }
    if (observer_ != nullptr) {
        const std::optional<Baseline>& baseline = page->editor.baseline();
        observer_->document_synced(
            id, baseline ? std::optional<std::int64_t>(baseline->stamp.mtime_us) : std::nullopt);
    }
    if (callbacks_.settled) {
        callbacks_.settled(id);
    }
}

void DocumentTabs::on_read_back_late(DocumentId id) {
    Page* page = find_page(id);
    if (page == nullptr) {
        return;
    }
    if (page->editor.read_back() != EditorPage::ReadBack::Unreadable) {
        list_.set_deleted_on_disk(id, false); // as at the end of a save in time
        refresh_label(*page);
        callbacks_.changed();
    }
    report_baseline(id);
    if (callbacks_.read_back_late) {
        callbacks_.read_back_late(id);
    }
}

} // namespace vermilion::ui
