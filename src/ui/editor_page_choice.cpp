// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The page's part of the diff window's choices: the places that a merge left open, the edits of the
// choices, and the choices taken back.

#include <utility>

#include "ui/editor_page.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

bool EditorPage::places_hold() const {
    return !places_->empty() && merge_base() != nullptr && places_->theirs() == merge_base_.text;
}

std::vector<DiffPlace> EditorPage::open_places() const {
    return places_hold() ? places_->now(text()) : std::vector<DiffPlace>{};
}

std::size_t EditorPage::undecided() const {
    return places_hold() ? places_->undecided(text()) : 0;
}

void EditorPage::decide_all() {
    places_->clear();
    chosen_.clear();
}

bool EditorPage::editable() const {
    return !busy() && gtk_text_view_get_editable(GTK_TEXT_VIEW(view_)) != FALSE;
}

// Gives the edit that puts back what was there.
TextEdit EditorPage::change_text(const TextEdit& edit) {
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter begin;
    GtkTextIter end;
    gtk_text_buffer_get_iter_at_offset(buffer, &begin, static_cast<int>(edit.begin));
    gtk_text_buffer_get_iter_at_offset(buffer, &end, static_cast<int>(edit.end));
    TextEdit back;
    back.begin = edit.begin;
    back.text = gtkx::take_string(gtk_text_buffer_get_text(buffer, &begin, &end, TRUE));
    begin_own_step();
    gtk_text_buffer_begin_user_action(buffer);
    gtk_text_buffer_delete(buffer, &begin, &end); // begin is where the text was
    gtk_text_buffer_insert(buffer, &begin, edit.text.c_str(), static_cast<int>(edit.text.size()));
    gtk_text_buffer_end_user_action(buffer);
    back.end = static_cast<std::size_t>(gtk_text_iter_get_offset(&begin)); // now after the new text
    return back;
}

bool EditorPage::choose(const Choice& choice) {
    if (choice.edits != edits_ || !editable()) {
        return false;
    }
    if (!can_take_back()) {
        chosen_.clear();
    }
    Chosen step;
    const bool hold = places_hold();
    if (hold) {
        step.places = places_->state();
        if (choice.place) {
            places_->decide(text(), *choice.place);
        }
    }
    if (choice.edit) {
        const MergePlaces::State before = places_->state();
        step.back = change_text(*choice.edit);
        if (hold) {
            places_->follow(before, *choice.edit, choice.their_end);
        }
    }
    step.edits = edits_;
    if (chosen_.size() == kMostTakenBack) {
        chosen_.erase(chosen_.begin());
    }
    chosen_.push_back(std::move(step));
    return true;
}

bool EditorPage::can_take_back() const {
    return !chosen_.empty() && chosen_.back().edits == edits_ && editable();
}

bool EditorPage::take_back() {
    if (!can_take_back()) {
        return false;
    }
    const Chosen step = std::move(chosen_.back());
    chosen_.pop_back();
    if (step.back) {
        change_text(*step.back);
    }
    // A save or a load since then has made the file's version another one.
    if (step.places.theirs != nullptr && step.places.theirs == merge_base()) {
        places_->restore(step.places);
    }
    if (!chosen_.empty()) {
        chosen_.back().edits = edits_; // the text is as that choice left it
    }
    return true;
}

} // namespace vermilion::ui
