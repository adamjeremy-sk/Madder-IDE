// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The commands of the Edit menu that EditorPage carries out itself.

#include "ui/editor_page.h"

#include <cstdint>
#include <string>

namespace vermilion::ui {

namespace {

// A place by its line and the character in it, so that it can move with its line.
struct Place {
    int line = 0;
    int offset = 0;
};

Place place_of(GtkTextBuffer* buffer, GtkTextMark* mark) {
    GtkTextIter iter;
    gtk_text_buffer_get_iter_at_mark(buffer, &iter, mark);
    return {gtk_text_iter_get_line(&iter), gtk_text_iter_get_line_offset(&iter)};
}

GtkTextIter iter_at(GtkTextBuffer* buffer, const Place& place) {
    GtkTextIter iter;
    // False, with the end of the line or of the text, for a place beyond it.
    gtk_text_buffer_get_iter_at_line_offset(buffer, &iter, place.line, place.offset);
    return iter;
}

} // namespace

void EditorPage::insert(const std::string& text) {
    if (!editable()) {
        return;
    }
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_selection_bounds(buffer, &start, &end); // both the cursor without one
    gtk_text_buffer_begin_user_action(buffer);
    gtk_text_buffer_insert(buffer, &start, text.c_str(), static_cast<int>(text.size()));
    gtk_text_buffer_end_user_action(buffer);
    gtk_text_buffer_place_cursor(buffer, &start);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(view_), gtk_text_buffer_get_insert(buffer));
}

// GtkSourceView's own command does the moving. It leaves the moved lines selected, where the next
// key typed would replace them, so the cursor and the selection are put back.
void EditorPage::move_lines(bool down) {
    if (!editable()) {
        return;
    }
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(buffer_);
    Place cursor = place_of(buffer, gtk_text_buffer_get_insert(buffer));
    Place other = place_of(buffer, gtk_text_buffer_get_selection_bound(buffer));
    const std::uint64_t before = edits_;
    g_signal_emit_by_name(view_, "move-lines", down ? TRUE : FALSE);
    if (edits_ != before) {
        cursor.line += down ? 1 : -1;
        other.line += down ? 1 : -1;
    }
    const GtkTextIter cursor_at = iter_at(buffer, cursor);
    const GtkTextIter other_at = iter_at(buffer, other);
    gtk_text_buffer_select_range(buffer, &cursor_at, &other_at);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(view_), gtk_text_buffer_get_insert(buffer));
}

} // namespace vermilion::ui
