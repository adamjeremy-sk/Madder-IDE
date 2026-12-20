// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// SpellAdapter's marks: the misspelt word at a place, the next one, and a word's marks taken away.

#include "ui/spell_adapter.h"

#include <string>

#include "core/spell_word_list.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

// The marks of `word` go at once (as the list accepts it: Hello for hello); a piece on its way
// was asked with the old words, so its result is dropped and it is checked again.
void SpellAdapter::forget_word(const std::string& word) {
    if (!on_) {
        return;
    }
    ++generation_;
    WordList one;
    one.add(word);
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter at;
    gtk_text_buffer_get_start_iter(text, &at);
    if (!gtk_text_iter_starts_tag(&at, misspelt_) &&
        !gtk_text_iter_forward_to_tag_toggle(&at, misspelt_)) {
        return;
    }
    do {
        GtkTextIter end = at;
        gtk_text_iter_forward_to_tag_toggle(&end, misspelt_);
        const std::string spelt = gtkx::take_string(gtk_text_iter_get_slice(&at, &end));
        if (one.accepts(spelt)) {
            gtk_text_buffer_remove_tag(text, misspelt_, &at, &end);
        }
        at = end;
    } while (gtk_text_iter_forward_to_tag_toggle(&at, misspelt_));
    gtk_widget_queue_draw(view_);
    schedule(0);
}

bool SpellAdapter::misspelt_at(const GtkTextIter& at, GtkTextIter* start, GtkTextIter* end) const {
    GtkTextIter inside = at;
    if (!gtk_text_iter_has_tag(&inside, misspelt_)) {
        if (!gtk_text_iter_ends_tag(&inside, misspelt_) || !gtk_text_iter_backward_char(&inside)) {
            return false;
        }
    }
    *start = inside;
    if (!gtk_text_iter_starts_tag(start, misspelt_)) {
        gtk_text_iter_backward_to_tag_toggle(start, misspelt_);
    }
    *end = inside;
    gtk_text_iter_forward_to_tag_toggle(end, misspelt_);
    return true;
}

bool SpellAdapter::next_misspelt(const GtkTextIter& from, bool forward, GtkTextIter* start,
                                 GtkTextIter* end) const {
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter at = from;
    GtkTextIter word_start;
    GtkTextIter word_end;
    if (misspelt_at(at, &word_start, &word_end)) {
        at = forward ? word_end : word_start; // past the word the search starts in
    }
    for (int round = 0; round < 2; ++round) {
        GtkTextIter found = at;
        const bool moved = forward ? gtk_text_iter_forward_to_tag_toggle(&found, misspelt_)
                                   : gtk_text_iter_backward_to_tag_toggle(&found, misspelt_);
        if (moved) {
            // Forward stops at a word's start; backward at a word's end, so step into it.
            GtkTextIter inside = found;
            if (!forward) {
                gtk_text_iter_backward_char(&inside);
            }
            if (misspelt_at(inside, start, end)) {
                return true;
            }
        }
        if (forward) {
            gtk_text_buffer_get_start_iter(text, &at); // round the end of the text
        } else {
            gtk_text_buffer_get_end_iter(text, &at);
        }
        if (gtk_text_iter_has_tag(&at, misspelt_)) {
            return misspelt_at(at, start, end);
        }
    }
    return false;
}

} // namespace vermilion::ui
