// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// select_misspelt(): the next or previous misspelt word from the cursor, selected and shown.

#include "ui/spell_commands.h"

namespace vermilion::ui {

bool select_misspelt(GtkTextView* view, const SpellAdapter& adapter, bool forward) {
    GtkTextBuffer* text = gtk_text_view_get_buffer(view); // borrowed
    GtkTextIter cursor;
    gtk_text_buffer_get_iter_at_mark(text, &cursor, gtk_text_buffer_get_insert(text));
    GtkTextIter start;
    GtkTextIter end;
    if (!adapter.next_misspelt(cursor, forward, &start, &end)) {
        return false;
    }
    gtk_text_buffer_select_range(text, forward ? &end : &start, forward ? &start : &end);
    gtk_text_view_scroll_to_mark(view, gtk_text_buffer_get_insert(text), 0.1, FALSE, 0.0, 0.0);
    return true;
}

} // namespace vermilion::ui
