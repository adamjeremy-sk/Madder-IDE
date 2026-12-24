// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The rows of a diff: the blocks side by side, the list of changes, the folds and their texts.

#include "core/diff_rows.h"

#include <algorithm>
#include <utility>

#include "core/count_text.h"
#include "core/translate.h"

namespace vermilion {
namespace {

// Builds the DiffLayout in one pass over the blocks, appending rows only at the end.
class Layout {
public:
    explicit Layout(const std::vector<DiffBlock>& blocks) : blocks_(blocks) {}

    DiffLayout finish() { return std::move(layout_); }

    void add_same_block(std::size_t index, bool folding) {
        const DiffBlock& block = blocks_[index];
        const std::size_t length = block.a_end - block.a_begin;
        const std::size_t before = (index == 0) ? 0 : kDiffContextRows;
        const std::size_t after = (index + 1 == blocks_.size()) ? 0 : kDiffContextRows;
        if (!folding || length < before + after + kDiffFoldMinimum) {
            add_same_run(block.a_begin, block.b_begin, length);
            return;
        }
        const std::size_t hidden = length - before - after;
        add_same_run(block.a_begin, block.b_begin, before);
        DiffFold fold;
        fold.marker = layout_.rows.size();
        add_row(RowKind::Marker, kDiffNoLine, kDiffNoLine);
        fold.begin = layout_.rows.size();
        add_same_run(block.a_begin + before, block.b_begin + before, hidden);
        fold.end = layout_.rows.size();
        add_same_run(block.a_begin + before + hidden, block.b_begin + before + hidden, after);
        layout_.folds.push_back(fold);
    }

    void add_changed_block(const DiffBlock& block) {
        const std::size_t left = block.a_end - block.a_begin;
        const std::size_t right = block.b_end - block.b_begin;
        const std::size_t paired = std::min(left, right);
        DiffChange change;
        change.row_begin = layout_.rows.size();
        change.a_begin = block.a_begin;
        change.a_end = block.a_end;
        change.b_begin = block.b_begin;
        change.b_end = block.b_end;
        change.limited = block.limited;
        change.place = block.place;
        for (std::size_t i = 0; i < paired; ++i) {
            add_row(RowKind::Changed, block.a_begin + i, block.b_begin + i);
        }
        for (std::size_t i = paired; i < left; ++i) {
            add_row(RowKind::Removed, block.a_begin + i, kDiffNoLine);
        }
        for (std::size_t i = paired; i < right; ++i) {
            add_row(RowKind::Added, kDiffNoLine, block.b_begin + i);
        }
        change.row_end = layout_.rows.size();
        layout_.changes.push_back(change);
    }

private:
    void add_row(RowKind kind, std::size_t left, std::size_t right) {
        layout_.rows.push_back(DiffRow{kind, left, right});
    }

    void add_same_run(std::size_t a, std::size_t b, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            add_row(RowKind::Same, a + i, b + i);
        }
    }

    const std::vector<DiffBlock>& blocks_;
    DiffLayout layout_;
};

// The words of one side of the status text: "no lines", "line N" or "lines N to M", and the place.
std::string side_words(std::size_t begin, std::size_t end, std::string_view place) {
    const char* text = tr("lines {first} to {last} {place}");
    if (begin == end) {
        text = tr("no lines {place}");
    } else if (end - begin == 1) {
        // Translators: "line 7 on disk"; {place} is one of the texts "on disk", "in the editor"...
        text = tr("line {first} {place}");
    }
    return fill(text, {{"first", with_commas(begin + 1)},
                       {"last", with_commas(end)},
                       {"place", std::string(place)}});
}

} // namespace

DiffLayout diff_layout(const std::vector<DiffBlock>& blocks) {
    Layout layout(blocks);
    const bool folding = std::any_of(blocks.begin(), blocks.end(), [](const DiffBlock& b) {
        return b.kind == BlockKind::Changed;
    });
    for (std::size_t i = 0; i < blocks.size(); ++i) {
        if (blocks[i].kind == BlockKind::Changed) {
            layout.add_changed_block(blocks[i]);
        } else {
            layout.add_same_block(i, folding);
        }
    }
    return layout.finish();
}

std::string fold_marker_text(std::size_t lines) {
    return fill(tr_count("{count} unchanged line", "{count} unchanged lines", lines),
                {{"count", with_commas(lines)}});
}

std::string change_text(const DiffLayout& layout, std::size_t index, std::string_view left_place,
                        std::string_view right_place) {
    if (index >= layout.changes.size()) {
        return "";
    }
    const DiffChange& change = layout.changes[index];
    std::string number =
        fill(tr("Change {number} of {total}"),
             {{"number", with_commas(index + 1)}, {"total", with_commas(layout.changes.size())}});
    if (change.place != kNoPlace) {
        std::size_t before = 0;
        std::size_t all = 0;
        for (std::size_t i = 0; i < layout.changes.size(); ++i) {
            if (layout.changes[i].place != kNoPlace) {
                ++all;
                before += i < index ? 1 : 0;
            }
        }
        number = fill(tr("Undecided {number} of {total}"),
                      {{"number", with_commas(before + 1)}, {"total", with_commas(all)}});
    }
    // Translators: "Change 2 of 5: lines 3 to 5 in the editor, no lines on disk".
    const std::string text =
        fill(tr("{change}: {left}, {right}"),
             {{"change", number},
              {"left", side_words(change.a_begin, change.a_end, left_place)},
              {"right", side_words(change.b_begin, change.b_end, right_place)}});
    return change.limited ? text + ". " + tr(kDiffLimitedNote) : text;
}

} // namespace vermilion
