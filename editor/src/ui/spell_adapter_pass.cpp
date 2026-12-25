// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// SpellAdapter's pass over the text: the next piece, its main-thread half, its worker half, and
// its result.

#include "ui/spell_adapter.h"

#include <glib.h>

#include <algorithm>
#include <ctime>
#include <utility>

#include "ui/gtkx/string.h"
#include "ui/spell_regions.h"

namespace vermilion::ui {

namespace {

// How far a piece that ends inside a long line looks for a blank to end at.
constexpr int kBlankSearchChars = 4096;

// How long one step works the frontier forward, in microseconds (a piece at a time, at least one).
constexpr std::int64_t kFrontierStepUs = 8000;

// The processor time the calling thread has used, in microseconds.
std::int64_t thread_time_us() {
    timespec now{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &now);
    return static_cast<std::int64_t>(now.tv_sec) * 1000000 + now.tv_nsec / 1000;
}

// The first text at or after `from` and before `to` without the tag `checked`; false when all of
// it has the tag.
bool first_unchecked(GtkTextTag* checked, const GtkTextIter& from, const GtkTextIter& to,
                     GtkTextIter* found) {
    *found = from;
    if (gtk_text_iter_has_tag(found, checked)) {
        gtk_text_iter_forward_to_tag_toggle(found, checked);
    }
    return gtk_text_iter_compare(found, &to) < 0;
}

} // namespace

void SpellAdapter::schedule(unsigned delay_ms) {
    if (on_) {
        step_timer_.start(delay_ms, [this] { step(); });
    }
}

void SpellAdapter::step() {
    if (!on_ || piece_.has_value() || edit_pause_.pending()) {
        return; // the piece's result, or the pause's end, schedules the next step
    }
    if (busy_ && busy_()) {
        schedule(kBusyWaitMs);
        return;
    }
    const std::int64_t began = thread_time_us();
    GtkTextIter start;
    GtkTextIter end;
    if (checker_.language_for(own_language_).empty() || !next_piece(&start)) {
        settled_ = true; // all checked, or no dictionary to check with
        return;
    }
    if (has_context_classes(buffer_) && !work_frontier(start)) {
        note_step(began);
        schedule(0); // the frontier moved a piece forward; on with the next step
        return;
    }
    cut_piece(start, &end);
    if (has_context_classes(buffer_)) {
        gtk_source_buffer_ensure_highlight(buffer_, &start, &end);
        GtkTextIter frontier;
        gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(buffer_), &frontier, frontier_);
        if (gtk_text_iter_compare(&frontier, &end) < 0) {
            gtk_text_buffer_move_mark(GTK_TEXT_BUFFER(buffer_), frontier_, &end);
        }
    }
    send(start, end);
    note_step(began);
}

// The first unchecked text in view, else after the view, else before it.
bool SpellAdapter::next_piece(GtkTextIter* start) const {
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    GtkTextIter first;
    GtkTextIter last;
    gtk_text_buffer_get_bounds(text, &first, &last);
    GdkRectangle visible;
    gtk_text_view_get_visible_rect(GTK_TEXT_VIEW(view_), &visible);
    GtkTextIter top;
    GtkTextIter bottom;
    gtk_text_view_get_line_at_y(GTK_TEXT_VIEW(view_), &top, visible.y, nullptr);
    gtk_text_view_get_line_at_y(GTK_TEXT_VIEW(view_), &bottom, visible.y + visible.height, nullptr);
    gtk_text_iter_forward_line(&bottom);
    return first_unchecked(checked_, top, bottom, start) ||
           first_unchecked(checked_, bottom, last, start) ||
           first_unchecked(checked_, first, top, start);
}

// From `start`, about kPieceChars characters: to the next blank or line end when the cut falls
// inside a line (no further than kBlankSearchChars), and never into checked text.
void SpellAdapter::cut_piece(const GtkTextIter& start, GtkTextIter* end) const {
    *end = start;
    gtk_text_iter_forward_chars(end, kPieceChars);
    for (int looked = 0;
         looked < kBlankSearchChars && !gtk_text_iter_is_end(end) &&
         !gtk_text_iter_starts_line(end) && !g_unichar_isspace(gtk_text_iter_get_char(end));
         ++looked) {
        gtk_text_iter_forward_char(end);
    }
    GtkTextIter checked = start;
    if (gtk_text_iter_forward_to_tag_toggle(&checked, checked_) &&
        gtk_text_iter_compare(&checked, end) < 0) {
        *end = checked;
    }
}

// Whether the text from `start` is worked through; if not, works the frontier forward towards it,
// a piece of GtkSourceView's work at a time for about kFrontierStepUs, and gives false.
bool SpellAdapter::work_frontier(const GtkTextIter& start) {
    GtkTextIter frontier;
    gtk_text_buffer_get_iter_at_mark(GTK_TEXT_BUFFER(buffer_), &frontier, frontier_);
    if (gtk_text_iter_compare(&start, &frontier) <= 0) {
        return true;
    }
    const std::int64_t until = g_get_monotonic_time() + kFrontierStepUs;
    do {
        GtkTextIter ahead = frontier;
        gtk_text_iter_forward_chars(&ahead, kPieceChars);
        if (gtk_text_iter_compare(&ahead, &start) > 0) {
            ahead = start;
        }
        gtk_source_buffer_ensure_highlight(buffer_, &frontier, &ahead);
        frontier = ahead;
    } while (gtk_text_iter_compare(&frontier, &start) < 0 && g_get_monotonic_time() < until);
    gtk_text_buffer_move_mark(GTK_TEXT_BUFFER(buffer_), frontier_, &frontier);
    return false;
}

// The main thread's half: the regions and the text, then the worker's half. The worker gets only
// copies and shared values that are never changed (the words, the pool).
void SpellAdapter::send(const GtkTextIter& start, const GtkTextIter& end) {
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    Piece piece;
    piece.start = gtk_text_buffer_create_mark(text, nullptr, &start, TRUE);
    piece.end = gtk_text_buffer_create_mark(text, nullptr, &end, FALSE);
    piece.generation = generation_;
    piece_ = piece;
    std::vector<CharRange> regions = checked_regions(buffer_, start, end);
    std::string slice = gtkx::take_string(gtk_text_iter_get_slice(&start, &end));
    const SpellRules rules = spell_rules_of(buffer_);
    const std::string language = checker_.language_for(own_language_);
    std::shared_ptr<const SpellWords> words = checker_.words();
    std::shared_ptr<SpellPool> pool = checker_.pool();
    // The part in view goes to GIO's worker threads at the normal priority, so a busy machine does
    // not keep it waiting; the rest goes to a thread in the idle class.
    const BackgroundPriority priority =
        in_view(start, end) ? BackgroundPriority::Normal : BackgroundPriority::Low;
    jobs_.run<Found>(
        [slice = std::move(slice), regions = std::move(regions), rules, language, words,
         pool](const CancelCheck& cancelled) {
            Found found;
            SpellPool::Lease lease = pool->take(language);
            if (!lease) {
                found.dictionary = false;
                return found;
            }
            const auto known = [&lease, &words](std::string_view word) {
                return lease->knows(word, words->personal) || words->accepted.accepts(word);
            };
            found.misspelt = misspelt_in(slice, regions, rules, known, cancelled);
            return found;
        },
        [this](Found found) { receive(std::move(found)); }, priority);
}

// Back on the main loop: a result whose piece was touched, or whose stamp is old, is dropped (the
// piece stays unchecked); otherwise the piece's marks are replaced and it is checked.
void SpellAdapter::receive(Found found) {
    const std::int64_t began = thread_time_us();
    if (!piece_.has_value()) {
        return;
    }
    ++received_;
    const bool stale = piece_->touched || piece_->generation != generation_ || !on_;
    GtkTextBuffer* text = GTK_TEXT_BUFFER(buffer_);
    if (!stale) {
        GtkTextIter start;
        GtkTextIter end;
        gtk_text_buffer_get_iter_at_mark(text, &start, piece_->start);
        gtk_text_buffer_get_iter_at_mark(text, &end, piece_->end);
        gtk_text_buffer_remove_tag(text, misspelt_, &start, &end);
        const int base = gtk_text_iter_get_offset(&start);
        for (const CharRange& range : found.misspelt) {
            GtkTextIter from;
            GtkTextIter to;
            gtk_text_buffer_get_iter_at_offset(text, &from, base + static_cast<int>(range.begin));
            gtk_text_buffer_get_iter_at_offset(text, &to, base + static_cast<int>(range.end));
            gtk_text_buffer_apply_tag(text, misspelt_, &from, &to);
        }
        gtk_text_buffer_apply_tag(text, checked_, &start, &end);
        if (in_view(start, end)) {
            gtk_widget_queue_draw(view_); // the view draws the dots only when it is drawn
        }
    }
    end_piece();
    note_step(began);
    if (found.dictionary || stale) {
        schedule(0);
    }
}

bool SpellAdapter::in_view(const GtkTextIter& start, const GtkTextIter& end) const {
    GdkRectangle visible;
    gtk_text_view_get_visible_rect(GTK_TEXT_VIEW(view_), &visible);
    GtkTextIter top;
    GtkTextIter bottom;
    gtk_text_view_get_line_at_y(GTK_TEXT_VIEW(view_), &top, visible.y, nullptr);
    gtk_text_view_get_line_at_y(GTK_TEXT_VIEW(view_), &bottom, visible.y + visible.height, nullptr);
    gtk_text_iter_forward_line(&bottom);
    return gtk_text_iter_compare(&start, &bottom) <= 0 && gtk_text_iter_compare(&end, &top) >= 0;
}

void SpellAdapter::end_piece() {
    if (!piece_.has_value()) {
        return;
    }
    gtk_text_buffer_delete_mark(GTK_TEXT_BUFFER(buffer_), piece_->start);
    gtk_text_buffer_delete_mark(GTK_TEXT_BUFFER(buffer_), piece_->end);
    piece_.reset();
}

void SpellAdapter::note_step(std::int64_t began) {
    longest_step_us_ = std::max(longest_step_us_, thread_time_us() - began);
}

} // namespace vermilion::ui
