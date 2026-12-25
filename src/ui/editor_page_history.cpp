// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// An Undo or a Redo of a document's page: what it tells, and whether the text is the file's again.

#include <cstdint>
#include <string>

#include "core/file_hash.h"
#include "ui/editor_page.h"

namespace vermilion::ui {

// One Undo or Redo can be thousands of edits (a Replace All, a merge): they are told once.
void EditorPage::begin_history() {
    modified_before_history_ = gtk_text_buffer_get_modified(GTK_TEXT_BUFFER(buffer_)) != FALSE;
    in_history_.hold();
}

// The buffer's own flag cannot be believed after an Undo: GTK 4.14 keeps with each edit whether the
// text was modified then, and joins edits without regard to a save between them, so that text which
// an Undo brought back, and which no file holds, came out as saved and was closed without a
// question. The text itself decides.
void EditorPage::end_history() {
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(buffer_);
    const bool modified = in_no_file_ || !file_text_ || !text_is(*file_text_);
    gtk_text_buffer_set_modified(buffer, modified ? TRUE : FALSE);
    if (reading_back_) {
        modified_before_save_ = modified; // what end_save() compares with
    }
    const HeldEvents::Pending pending = in_history_.release();
    if (loading()) {
        return;
    }
    if (pending.edited) {
        callbacks_.edited();
    }
    if (modified != modified_before_history_) {
        callbacks_.modified(modified);
    }
    if (pending.cursor) {
        callbacks_.cursor();
    }
}

// After a good save: an edit made while the file was read back may have been undone since.
void EditorPage::settle_modified() {
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(buffer_);
    if (gtk_text_buffer_get_modified(buffer) != FALSE && file_text_ && text_is(*file_text_)) {
        gtk_text_buffer_set_modified(buffer, FALSE);
    }
}

// The view turns its Undo and Redo off when the history changes while it cannot be edited, as at
// the end of a Replace All, and does not turn them on again with the editing.
void EditorPage::allow_history() {
    GtkWidget* view = GTK_WIDGET(view_);
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(buffer_);
    const bool editable = gtk_text_view_get_editable(GTK_TEXT_VIEW(view_)) != FALSE;
    gtk_widget_action_set_enabled(view, "text.undo",
                                  editable && gtk_text_buffer_get_can_undo(buffer) != FALSE);
    gtk_widget_action_set_enabled(view, "text.redo",
                                  editable && gtk_text_buffer_get_can_redo(buffer) != FALSE);
}

EditorPage::TextMark EditorPage::text_mark() const {
    const std::string now = text();
    return TextMark{gtk_text_buffer_get_char_count(GTK_TEXT_BUFFER(buffer_)),
                    hash_bytes(now.data(), now.size())};
}

// The length is compared first: after most edits it is another, and a long text is not read again.
bool EditorPage::text_is(const TextMark& mark) const {
    return gtk_text_buffer_get_char_count(GTK_TEXT_BUFFER(buffer_)) == mark.characters &&
           text_mark() == mark;
}

} // namespace vermilion::ui
