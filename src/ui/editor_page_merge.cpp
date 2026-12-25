// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The page's part of a merge with its changed file: the text both started from, the edits, and
// what an Undo after it means.

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "core/diff_source.h"
#include "ui/editor_page.h"

namespace vermilion::ui {

// A text too large for the diff window is not kept: it is not merged either.
void EditorPage::set_merge_base(FileText file) {
    if (file.text != nullptr && file.text->size() > kDiffMaxBytes) {
        file.text.reset();
    }
    merge_base_ = std::move(file);
}

std::optional<MergeTexts> EditorPage::begin_merge() {
    if (busy() || merge_base() == nullptr) {
        return std::nullopt;
    }
    set_locked(true);
    edits_at_merge_ = edits_;
    return MergeTexts{merge_base_, std::make_shared<const std::string>(text()), open_places()};
}

void EditorPage::give_up_merge() {
    set_locked(false);
}

// From the last edit to the first, so that the places of those before it stay as they are.
void EditorPage::make_edits(const GatheredEdits& gathered) {
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter cursor;
    GtkTextIter bound;
    gtk_text_buffer_get_iter_at_mark(buffer, &cursor, gtk_text_buffer_get_insert(buffer));
    gtk_text_buffer_get_iter_at_mark(buffer, &bound, gtk_text_buffer_get_selection_bound(buffer));
    const auto cursor_at = static_cast<std::size_t>(gtk_text_iter_get_offset(&cursor));
    const auto bound_at = static_cast<std::size_t>(gtk_text_iter_get_offset(&bound));
    gtk_text_buffer_begin_user_action(buffer);
    for (auto edit = gathered.edits.rbegin(); edit != gathered.edits.rend(); ++edit) {
        GtkTextIter begin;
        GtkTextIter end;
        gtk_text_buffer_get_iter_at_offset(buffer, &begin, static_cast<int>(edit->begin));
        gtk_text_buffer_get_iter_at_offset(buffer, &end, static_cast<int>(edit->end));
        gtk_text_buffer_delete(buffer, &begin, &end); // begin is where the text was
        gtk_text_buffer_insert(buffer, &begin, edit->text.c_str(),
                               static_cast<int>(edit->text.size()));
    }
    gtk_text_buffer_end_user_action(buffer);
    if (gathered.moves.empty()) {
        return; // the cursor went with each edit
    }
    gtk_text_buffer_get_iter_at_offset(buffer, &cursor,
                                       static_cast<int>(moved_offset(gathered.moves, cursor_at)));
    gtk_text_buffer_get_iter_at_offset(buffer, &bound,
                                       static_cast<int>(moved_offset(gathered.moves, bound_at)));
    gtk_text_buffer_select_range(buffer, &cursor, &bound);
    gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(view_), gtk_text_buffer_get_insert(buffer), 0.1,
                                 FALSE, 0.0, 0.0);
}

// The next edits are a step of their own in the undo history: without this empty one, GTK would
// join them with the edit before when that has been undone and made again.
void EditorPage::begin_own_step() {
    gtk_text_buffer_begin_user_action(GTK_TEXT_BUFFER(buffer_));
    gtk_text_buffer_end_user_action(GTK_TEXT_BUFFER(buffer_));
}

// The page is unlocked last: until then its edits are held back, and told once.
bool EditorPage::end_merge(const GatheredEdits& edits, const FileStamp& stamp, FileText theirs,
                           const std::vector<DiffPlace>& places) {
    if (edits_ != edits_at_merge_ || !baseline_) {
        set_locked(false);
        return false;
    }
    begin_own_step();
    if (!edits.edits.empty()) {
        make_edits(edits);
    }
    if (!before_merge_) {
        before_merge_ = Known{*baseline_, std::move(merge_base_)};
    }
    baseline_->stamp = stamp;
    merge_base_ = std::move(theirs);
    if (places.empty()) {
        places_->clear();
    } else {
        places_->set(merge_base_.text, text(), places);
    }
    file_text_.reset(); // the text may be as it was after an Undo, but the file is not
    set_locked(false);
    return true;
}

// What the Undo took back is not asked: GTK joins steps, and the same text can come from other
// ones, so that the changes of another program went from the text without a word. The earliest of
// several merges counts, because the Undos may have gone behind them all. While a save's file is
// read back nothing is known yet: this comes again when the answer is there.
void EditorPage::look_behind_merge() {
    if (!before_merge_ || saving() || merge_base_.text == before_merge_->base.text) {
        return; // the last: an Undo before this one did it
    }
    baseline_ = before_merge_->baseline;
    merge_base_ = in_no_file_ ? FileText{} : before_merge_->base;
    if (callbacks_.undone_after_merge) {
        callbacks_.undone_after_merge();
    }
}

} // namespace vermilion::ui
