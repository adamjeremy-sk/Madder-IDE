// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// TextPassage: the marks round a selection, and the text between them.

#include "ui/text_passage.h"

#include <gtk/gtk.h>

#include <string>

#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

TextPassage::TextPassage(GtkTextBuffer* buffer)
    : buffer_(gtkx::ObjectPtr<GtkTextBuffer>::ref(buffer)) {
    GtkTextIter start;
    GtkTextIter end;
    if (gtk_text_buffer_get_selection_bounds(buffer, &start, &end) == FALSE) {
        return;
    }
    // Left gravity at the start and right gravity at the end: what is typed there is inside.
    start_ = gtk_text_buffer_create_mark(buffer, nullptr, &start, TRUE);
    end_ = gtk_text_buffer_create_mark(buffer, nullptr, &end, FALSE);
}

TextPassage::~TextPassage() {
    if (selection()) {
        gtk_text_buffer_delete_mark(buffer_.get(), start_);
        gtk_text_buffer_delete_mark(buffer_.get(), end_);
    }
}

std::size_t TextPassage::start() const {
    if (!selection()) {
        return 0;
    }
    GtkTextIter start;
    gtk_text_buffer_get_iter_at_mark(buffer_.get(), &start, start_);
    return static_cast<std::size_t>(gtk_text_iter_get_offset(&start));
}

std::string TextPassage::text() const {
    GtkTextIter start;
    GtkTextIter end;
    if (selection()) {
        gtk_text_buffer_get_iter_at_mark(buffer_.get(), &start, start_);
        gtk_text_buffer_get_iter_at_mark(buffer_.get(), &end, end_);
    } else {
        gtk_text_buffer_get_bounds(buffer_.get(), &start, &end);
    }
    return gtkx::take_string(gtk_text_buffer_get_text(buffer_.get(), &start, &end, TRUE));
}

} // namespace vermilion::ui
