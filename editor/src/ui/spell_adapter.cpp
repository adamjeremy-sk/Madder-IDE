// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// SpellAdapter's switches, and what edits, GtkSourceView and the checker change.

#include "ui/spell_adapter.h"

#include <utility>

#include "ui/editor_text_view.h"

namespace vermilion::ui {

// The tags and marks are the buffer's: created here and taken out again by the destructor.
SpellAdapter::SpellAdapter(GtkSourceBuffer* buffer, GtkWidget* view, SpellChecker& checker,
                           std::function<bool()> busy)
    : buffer_(buffer), view_(view), checker_(checker), busy_(std::move(busy)) {
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    misspelt_ = gtk_text_buffer_create_tag(text, nullptr, nullptr);
    checked_ = gtk_text_buffer_create_tag(text, nullptr, nullptr);
    GtkTextIter first;
    gtk_text_buffer_get_start_iter(text, &first);
    frontier_ = gtk_text_buffer_create_mark(text, nullptr, &first, TRUE);
    dirty_start_ = gtk_text_buffer_create_mark(text, nullptr, &first, TRUE);
    dirty_end_ = gtk_text_buffer_create_mark(text, nullptr, &first, FALSE);
    editor_text_view_set_underline(view_, misspelt_);
    inserted_ = gtkx::connect_after<void(GtkTextBuffer*, GtkTextIter*, gchar*, gint)>(
        buffer_, "insert-text",
        [this](GtkTextBuffer*, GtkTextIter* end, gchar* inserted, gint size) {
            GtkTextIter from = *end;
            gtk_text_iter_backward_chars(&from, static_cast<gint>(g_utf8_strlen(inserted, size)));
            note_edit(from, *end);
        });
    deleted_ = gtkx::connect_after<void(GtkTextBuffer*, GtkTextIter*, GtkTextIter*)>(
        buffer_, "delete-range",
        [this](GtkTextBuffer*, GtkTextIter* from, GtkTextIter* to) { note_edit(*from, *to); });
    language_changed_ = gtkx::connect<void(GObject*, GParamSpec*)>(
        buffer_, "notify::language", [this](GObject*, GParamSpec*) { reset(); });
    highlighted_ = gtkx::connect<void(GtkSourceBuffer*, GtkTextIter*, GtkTextIter*)>(
        buffer_, "highlight-updated", [this](GtkSourceBuffer*, GtkTextIter* from, GtkTextIter* to) {
            if (!on_) {
                return;
            }
            GtkTextIter frontier;
            gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(buffer_), &frontier, frontier_);
            if (gtk_text_iter_compare(from, &frontier) <= 0 &&
                gtk_text_iter_compare(to, &frontier) > 0) {
                gtk_text_buffer_move_mark(GTK_TEXT_BUFFER(buffer_), frontier_, to);
            }
            if (piece_.has_value() && touches_piece(*from, *to)) {
                piece_->touched = true;
            }
            uncheck_lines(*from, *to);
            schedule(0);
        });
    listener_ = checker_.listen([this](const std::string& word) { on_checker(word); });
    if (checking()) {
        start();
    }
}

SpellAdapter::~SpellAdapter() {
    checker_.forget(listener_);
    end_piece();
    editor_text_view_set_underline(view_, nullptr);
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    GtkTextTagTable* table = gtk_text_buffer_get_tag_table(text); // borrowed
    gtk_text_tag_table_remove(table, misspelt_);
    gtk_text_tag_table_remove(table, checked_);
    gtk_text_buffer_delete_mark(text, frontier_);
    gtk_text_buffer_delete_mark(text, dirty_start_);
    gtk_text_buffer_delete_mark(text, dirty_end_);
}

bool SpellAdapter::checking() const {
    return own_choice_.has_value() ? *own_choice_ : checker_.options().check;
}

void SpellAdapter::set_checking(bool on) {
    own_choice_ = on;
    if (on && !on_) {
        start();
    } else if (!on && on_) {
        stop();
    }
}

void SpellAdapter::set_language(const std::string& tag) {
    if (tag == own_language_) {
        return;
    }
    own_language_ = tag;
    reset();
}

std::string SpellAdapter::language() const {
    return checker_.language_for(own_language_);
}

void SpellAdapter::start() {
    on_ = true;
    reset();
}

// Everything goes: the marks, the checked text, a piece on its way and the waiting steps.
void SpellAdapter::stop() {
    on_ = false;
    ++generation_;
    end_piece();
    edit_pause_.stop();
    step_timer_.stop();
    dirty_ = false;
    settled_ = false;
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(text, &start, &end);
    gtk_text_buffer_remove_tag(text, misspelt_, &start, &end);
    gtk_text_buffer_remove_tag(text, checked_, &start, &end);
    gtk_widget_queue_draw(view_);
}

// Every piece is checked again; the marks stay until their piece's new result replaces them, so
// nothing flickers. The frontier goes back to the start (a new language has new classes).
void SpellAdapter::reset() {
    if (!on_) {
        return;
    }
    ++generation_;
    settled_ = false;
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(text, &start, &end);
    gtk_text_buffer_remove_tag(text, checked_, &start, &end);
    gtk_text_buffer_move_mark(text, frontier_, &start);
    schedule(0);
}

void SpellAdapter::on_checker(const std::string& word) {
    if (!word.empty()) {
        forget_word(word);
        return;
    }
    if (checking() && !on_) {
        start();
    } else if (!checking() && on_) {
        stop();
    } else {
        reset();
    }
}

void SpellAdapter::note_edit(const GtkTextIter& from, const GtkTextIter& to) {
    if (!on_) {
        return;
    }
    settled_ = false;
    if (piece_.has_value() && touches_piece(from, to)) {
        piece_->touched = true;
    }
    move_frontier_back(from);
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    if (!dirty_) {
        gtk_text_buffer_move_mark(text, dirty_start_, &from);
        gtk_text_buffer_move_mark(text, dirty_end_, &to);
        dirty_ = true;
    } else {
        GtkTextIter start;
        GtkTextIter end;
        gtk_text_buffer_get_iter_at_mark(text, &start, dirty_start_);
        gtk_text_buffer_get_iter_at_mark(text, &end, dirty_end_);
        if (gtk_text_iter_compare(&from, &start) < 0) {
            gtk_text_buffer_move_mark(text, dirty_start_, &from);
        }
        if (gtk_text_iter_compare(&to, &end) > 0) {
            gtk_text_buffer_move_mark(text, dirty_end_, &to);
        }
    }
    edit_pause_.start(kEditPauseMs, [this] { after_pause(); });
}

// The pause after edits: the touched lines lose the checked tag here, after the edits (a paste
// within the buffer brings the tags of the text it copied).
void SpellAdapter::after_pause() {
    if (dirty_) {
        GtkTextIter start;
        GtkTextIter end;
        gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(buffer_), &start, dirty_start_);
        gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(buffer_), &end, dirty_end_);
        dirty_ = false;
        uncheck_lines(start, end);
    }
    schedule(0);
}

void SpellAdapter::uncheck_lines(const GtkTextIter& from, const GtkTextIter& to) {
    GtkTextIter start = from;
    GtkTextIter end = to;
    gtk_text_iter_set_line_offset(&start, 0);
    if (!gtk_text_iter_ends_line(&end)) {
        gtk_text_iter_forward_to_line_end(&end);
    }
    gtk_text_iter_forward_char(&end); // the line feed too
    gtk_text_buffer_remove_tag(GTK_TEXT_BUFFER(buffer_), checked_, &start, &end);
    settled_ = false;
}

// GtkSourceView works an edited part through again from the edit's line: the frontier goes back
// to the start of the line before it.
void SpellAdapter::move_frontier_back(const GtkTextIter& to) {
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter frontier;
    gtk_text_buffer_get_iter_at_mark(text, &frontier, frontier_);
    GtkTextIter back = to;
    gtk_text_iter_set_line_offset(&back, 0);
    gtk_text_iter_backward_line(&back);
    if (gtk_text_iter_compare(&back, &frontier) < 0) {
        gtk_text_buffer_move_mark(text, frontier_, &back);
    }
}

int SpellAdapter::frontier() const {
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(buffer_), &at, frontier_);
    return gtk_text_iter_get_offset(&at);
}

bool SpellAdapter::touches_piece(const GtkTextIter& from, const GtkTextIter& to) const {
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(buffer_), &start, piece_->start);
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(buffer_), &end, piece_->end);
    return gtk_text_iter_compare(&from, &end) <= 0 && gtk_text_iter_compare(&to, &start) >= 0;
}

bool SpellAdapter::settled() const {
    return on_ && settled_ && !piece_.has_value() && !dirty_ && !edit_pause_.pending();
}

} // namespace vermilion::ui
