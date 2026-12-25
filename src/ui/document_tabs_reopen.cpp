// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Encoding > Reopen as: the file is read again through a FileProbe before its bytes replace the
// text.

#include "ui/document_tabs.h"

#include <memory>
#include <string>

#include "core/open_messages.h"
#include "core/translate.h"

namespace vermilion::ui {

// The page is locked while the probe reads, so the text the reopen replaces cannot be edited in
// the meantime.
void DocumentTabs::reopen(DocumentId id, TextEncoding encoding) {
    EditorPage* page = editor(id); // borrowed
    const DocumentRecord* record = list_.find(id);
    if (page == nullptr || record == nullptr || record->path.empty() || page->busy()) {
        return;
    }
    page->set_locked(true);
    reopens_[id] = std::make_unique<FileProbe>(
        record->path, FileProbe::Callbacks{[](int) {},
                                           [this, id, encoding](const FileProbe::Result& result) {
                                               on_reopen_probed(id, encoding, result);
                                           }});
    callbacks_.changed();
}

// Runs from the probe's own callback, which allows destroying the probe here: the result is copied
// first. A probe that failed changes nothing but the lock and says why.
void DocumentTabs::on_reopen_probed(DocumentId id, TextEncoding encoding,
                                    const FileProbe::Result& result) {
    const FileProbe::Result probed = result;
    reopens_.erase(id);
    EditorPage* page = editor(id); // borrowed
    const DocumentRecord* record = list_.find(id);
    if (page == nullptr || record == nullptr) {
        return;
    }
    page->set_locked(false);
    if (!probed.ok) {
        const std::string title = record->title;
        callbacks_.message(fill(tr("Could not reopen “{title}”."), {{"title", title}}));
        callbacks_.load_failed(fill(tr("Could not reopen “{title}”"), {{"title", title}}),
                               probed.error);
        callbacks_.changed();
        return;
    }
    TextFormat format = record->format;
    format.encoding = encoding;
    list_.set_format(id, format, record->mixed_line_endings);
    // Read-only again only if this encoding also leaves bytes that cannot be shown (on_loaded).
    list_.set_read_only(id, false);
    list_.set_encoding_chosen(id, true);
    if (observer_ != nullptr) {
        observer_->document_reloading(id);
    }
    page->load(record->path, encoding, probed.scan);
    callbacks_.changed();
}

} // namespace vermilion::ui
