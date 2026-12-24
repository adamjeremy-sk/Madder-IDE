// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The merge of two edited versions of a text: what to take from the other version into one's own.

#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/diff_engine.h"
#include "core/text_format.h"

namespace vermilion {

// A file as it was read: its text in UTF-8, and the encoding and line endings it had. The text is
// null when it is not known.
struct FileText {
    std::shared_ptr<const std::string> text;
    TextFormat format;
};

// The two texts of a document that a merge starts from, as the editor holds them.
struct MergeTexts {
    FileText base;                           // the file as it was last loaded or saved
    std::shared_ptr<const std::string> mine; // the text now
    std::vector<DiffPlace> open = {};        // the places that a merge before this one left open
};

// Lines of `mine` to replace by `text`. Lines count from 0 and `end` is not included; begin == end
// inserts before that line (after the last one when it is the number of lines).
struct MergeEdit {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::string text;
};

struct MergePlan {
    DiffStatus status = DiffStatus::Done; // Cancelled: everything else is empty
    // In order and never touching one another. Applied to `mine` they give the merged text.
    std::vector<MergeEdit> edits;
    std::size_t taken = 0; // the changes of `theirs` that the edits take
    // Where both versions changed the same lines, or lines that touch: `mine` stays as it is there,
    // and somebody has to choose. In order, `a` the lines of `theirs`, `b` those of the merged
    // text.
    std::vector<DiffPlace> places;
};

// `mine` and `theirs` both come from `base`. A change of `theirs` is taken where `mine` still is as
// `base` was. Where both changed the same lines, or lines that touch, `mine` stays as it is (Adam,
// 2026-12-23), and nothing counts when both made the same change. So no line that `mine` added or
// changed is ever touched, and the lines an edit replaces are lines of `base`.
//
// `open` are the places that a merge before this one left, `a` the lines of `base` (then `theirs`)
// and `b` those of `mine`: the ones where nobody has chosen yet stay places of this merge, also
// where `theirs` has not changed since.
//
// The texts are UTF-8 with every line ending made LF (DiffSide::text); a line is the text up to and
// including its LF, so a last line without one differs from the same line with one. `limits` holds
// for each of the two comparisons, `cancelled` as for diff_texts().
MergePlan plan_merge(std::string_view base, std::string_view mine, std::string_view theirs,
                     const DiffLimits& limits, const std::function<bool()>& cancelled,
                     const std::vector<DiffPlace>& open = {});

// An edit in characters of the text it is made in, as a text widget wants it.
struct TextEdit {
    std::size_t begin = 0; // code points before the edit
    std::size_t end = 0;   // where the replaced text ends
    std::string text;
};

// Lines `begin` to `end` (not included) of a text, counted from 0.
struct LineSpan {
    std::size_t begin = 0;
    std::size_t end = 0;
};

// Where an edit was made, and how many characters it put there.
struct TextMove {
    std::size_t begin = 0;
    std::size_t end = 0;
    std::size_t characters = 0;
};

// The edits of a merge as a text widget is given them.
struct GatheredEdits {
    std::vector<TextEdit> edits;
    std::vector<TextMove> moves; // of the edits as they were, when some were joined; else empty
};

// The same edits in at most `most` pieces: neighbours are joined with the text of `original` (as in
// edits_in_characters()) between them. GTK takes a good part of a millisecond to undo one, so that
// the Undo of a file that was formatted anew, thousands of edits, would stop the window for
// seconds.
GatheredEdits gather_edits(std::string_view original, std::vector<TextEdit> edits,
                           std::size_t most);

// Where a cursor at `offset` belongs after the moves, as it would have gone with each edit: with
// its line when lines came or went above it, and behind the new text when its own was replaced.
std::size_t moved_offset(const std::vector<TextMove>& moves, std::size_t offset);

// The same edits for `original`, the text that `mine` was made from: UTF-8 whose lines may end with
// LF, CR LF or a lone CR.
std::vector<TextEdit> edits_in_characters(std::string_view original,
                                          const std::vector<MergeEdit>& edits);

// Characters `begin` to `end` of a text.
struct CharacterSpan {
    std::size_t begin = 0;
    std::size_t end = 0;
};

// The whole lines that `spans` of `original` touch, spans and lines in order: a span begins at the
// start of its first line and ends at the start of the line after its last. Lines as in
// edits_in_characters(). An empty span at the start of a line has no lines.
std::vector<LineSpan> lines_of_spans(std::string_view original,
                                     const std::vector<CharacterSpan>& spans);

} // namespace vermilion
