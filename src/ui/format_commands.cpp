// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Encoding > Reopen as and Save as, and the Line Ending menu, applied to one document.

#include "ui/format_commands.h"

#include <glib/gstdio.h>

#include <optional>
#include <utility>

#include "core/open_messages.h"
#include "core/save_messages.h"
#include "core/text_scan.h"
#include "core/translate.h"
#include "ui/close_dialog.h"
#include "ui/editor_page.h"

namespace vermilion::ui {

FormatCommands::FormatCommands(GtkWindow* parent, DocumentList& list, DocumentTabs& tabs,
                               Callbacks callbacks)
    : parent_(parent), list_(list), tabs_(tabs), callbacks_(std::move(callbacks)) {}

void FormatCommands::reopen_as(DocumentId id, const std::string& encoding_id) {
    const DocumentRecord* record = list_.find(id);
    EditorPage* editor = tabs_.editor(id);
    if (record == nullptr || editor == nullptr || record->path.empty()) {
        return;
    }
    if (editor->busy()) {
        callbacks_.message(busy_message(record->title));
        return;
    }
    std::optional<TextFormat> format = format_with_encoding(record->format, encoding_id);
    if (!format) {
        return;
    }
    // The size from one look at the file, as File > Open takes it: a file that cannot be measured
    // now goes on, and the probe of the reopen reports it.
    GStatBuf info;
    const bool measured = g_stat(record->path.c_str(), &info) == 0;
    const std::uint64_t size = measured ? static_cast<std::uint64_t>(info.st_size) : 0;
    if (!measured || !over_large_file_limit(size, large_file_limit_)) {
        reopen_checked(id, *format);
        return;
    }
    const OpenQuestion question = large_file_question(record->title, size);
    put_question(question.message, question.detail, {tr("Reopen Anyway"), tr("Cancel")},
                 [this, id, chosen = *format](int button) {
                     if (button == 0) {
                         reopen_checked(id, chosen);
                     }
                 });
}

// The size is settled: a document with unsaved changes asks about them. The document takes the
// encoding only once its file has been read again (DocumentTabs::reopen).
void FormatCommands::reopen_checked(DocumentId id, const TextFormat& chosen) {
    const DocumentRecord* record = list_.find(id);
    if (record == nullptr) {
        return;
    }
    auto reload = [this, id, encoding = chosen.encoding] {
        if (list_.find(id) != nullptr) {
            tabs_.reopen(id, encoding);
        }
    };
    if (!record->modified) {
        reload();
        return;
    }
    OpenQuestion question = reopen_question(record->title, encoding_label(chosen));
    put_question(question.message, question.detail,
                 {tr("Save and Reopen"), tr("Discard Changes and Reopen"), tr("Cancel")},
                 [this, id, reload](int button) {
                     if (button == 0) {
                         callbacks_.save(id, [reload](bool saved) {
                             if (saved) {
                                 reload();
                             }
                         });
                     } else if (button == 1) {
                         reload();
                     }
                 });
}

// The byte-order mark lives in the text, so changing it is an edit; any other change marks the
// text as changed so that the next save writes the new format.
void FormatCommands::save_with_encoding(DocumentId id, const std::string& encoding_id) {
    const DocumentRecord* record = list_.find(id);
    EditorPage* editor = tabs_.editor(id);
    if (record == nullptr || editor == nullptr || record->read_only || editor->busy()) {
        return;
    }
    std::optional<TextFormat> format = format_with_encoding(record->format, encoding_id);
    if (!format) {
        return;
    }
    list_.set_format(id, *format, record->mixed_line_endings);
    if (format->bom != editor->starts_with_bom()) {
        editor->set_bom(format->bom);
    } else {
        editor->mark_modified();
    }
    callbacks_.message(next_save_message(*format));
    callbacks_.changed();
}

void FormatCommands::set_line_ending(DocumentId id, const std::string& line_ending_id) {
    const DocumentRecord* record = list_.find(id);
    EditorPage* editor = tabs_.editor(id);
    std::optional<LineEnding> ending = line_ending_from_id(line_ending_id);
    if (record == nullptr || editor == nullptr || record->read_only || editor->busy() || !ending) {
        return;
    }
    TextFormat format = record->format;
    format.line_ending = *ending;
    list_.set_format(id, format, false);
    editor->mark_modified();
    callbacks_.message(next_save_message(format));
    callbacks_.changed();
}

void FormatCommands::put_question(const std::string& message, const std::string& detail,
                                  const std::vector<std::string>& buttons,
                                  std::function<void(int)> on_answer) {
    if (asker_) {
        asker_(message, detail, buttons, std::move(on_answer));
        return;
    }
    ask(parent_, message, detail, buttons, std::move(on_answer));
}

} // namespace vermilion::ui
