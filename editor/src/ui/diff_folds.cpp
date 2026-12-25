// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fold tags of a diff pane's buffer: made, applied in batches, opened, closed and all shown.

#include "ui/diff_folds.h"

#include <algorithm>

namespace vermilion::ui {

namespace {

GtkTextIter row_start(GtkTextBuffer* buffer, std::size_t row) {
    const std::size_t count = static_cast<std::size_t>(gtk_text_buffer_get_line_count(buffer));
    if (row >= count) {
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(buffer, &end);
        return end;
    }
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_line(buffer, &at, static_cast<int>(row));
    return at;
}

void tag_rows(GtkTextBuffer* buffer, GtkTextTag* tag, std::size_t begin, std::size_t end, bool on) {
    GtkTextIter from = row_start(buffer, begin);
    GtkTextIter to = row_start(buffer, end);
    if (on) {
        gtk_text_buffer_apply_tag(buffer, tag, &from, &to);
    } else {
        gtk_text_buffer_remove_tag(buffer, tag, &from, &to);
    }
}

} // namespace

FoldTags add_fold_tags(GtkTextBuffer* buffer, const GdkRGBA& text, const GdkRGBA& row) {
    FoldTags tags;
    tags.hidden = gtk_text_buffer_create_tag(buffer, nullptr, "invisible", TRUE, nullptr);
    tags.marker = gtk_text_buffer_create_tag(buffer, nullptr, "weight", PANGO_WEIGHT_NORMAL,
                                             "style", PANGO_STYLE_NORMAL, "underline",
                                             PANGO_UNDERLINE_NONE, "strikethrough", FALSE, nullptr);
    tags.opened = gtk_text_buffer_create_tag(buffer, nullptr, "invisible", TRUE, nullptr);
    set_marker_colours(tags, text, row);
    return tags;
}

void set_marker_colours(const FoldTags& tags, const GdkRGBA& text, const GdkRGBA& row) {
    g_object_set(tags.marker, "foreground-rgba", &text, "background-rgba", &row, nullptr);
}

void tag_folds(GtkTextBuffer* buffer, const FoldTags& tags, const std::vector<DiffFold>& folds,
               std::size_t begin, std::size_t end) {
    for (std::size_t i = begin; i < end; ++i) {
        const DiffFold& fold = folds[i];
        tag_rows(buffer, tags.marker, fold.marker, fold.marker + 1, true);
        tag_rows(buffer, tags.hidden, fold.begin, fold.end, true);
    }
}

void open_fold(GtkTextBuffer* buffer, const FoldTags& tags, const DiffFold& fold) {
    tag_rows(buffer, tags.hidden, fold.begin, fold.end, false);
    tag_rows(buffer, tags.opened, fold.marker, fold.marker + 1, true);
}

void close_fold(GtkTextBuffer* buffer, const FoldTags& tags, const DiffFold& fold) {
    tag_rows(buffer, tags.hidden, fold.begin, fold.end, true);
    tag_rows(buffer, tags.opened, fold.marker, fold.marker + 1, false);
}

void show_all_folds(const FoldTags& tags, bool all) {
    if (all) {
        g_object_set(tags.hidden, "invisible-set", FALSE, nullptr);
        g_object_set(tags.marker, "invisible", TRUE, nullptr);
    } else {
        g_object_set(tags.hidden, "invisible", TRUE, nullptr);
        g_object_set(tags.marker, "invisible-set", FALSE, nullptr);
    }
}

std::size_t fold_of_marker(const std::vector<DiffFold>& folds, std::size_t row) {
    auto at = std::lower_bound(
        folds.begin(), folds.end(), row,
        [](const DiffFold& fold, std::size_t wanted) { return fold.marker < wanted; });
    if (at == folds.end() || at->marker != row) {
        return folds.size();
    }
    return static_cast<std::size_t>(at - folds.begin());
}

} // namespace vermilion::ui
