// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The places of a document where a merge left both versions to choose from.

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/diff_engine.h"
#include "core/text_merge.h"
#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

// Each place is known by its lines in the file's text, which does not change, and by two marks in
// the document, which go with it while the document is edited. It is always whole lines: when an
// edit joins a line of it with one outside, that line belongs to it, and two places that share a
// line count as one. Lines typed right below a place are outside it. Main loop only.
class MergePlaces {
public:
    // No places. `buffer` (borrowed) must outlive this object.
    explicit MergePlaces(GtkTextBuffer* buffer) : buffer_(buffer) {}
    ~MergePlaces() { clear(); }

    MergePlaces(const MergePlaces&) = delete;
    MergePlaces& operator=(const MergePlaces&) = delete;

    // The places are these from now on: `a` the lines of `theirs` (LF line endings), `b` those of
    // `text`, the whole text of the buffer as it is.
    void set(std::shared_ptr<const std::string> theirs, const std::string& text,
             const std::vector<DiffPlace>& places);
    void clear();
    bool empty() const { return spots_.empty(); }

    // The text whose lines the places name.
    const std::shared_ptr<const std::string>& theirs() const { return theirs_; }

    // The places as lines of both texts, in order; `text` is the whole text of the buffer now.
    std::vector<DiffPlace> now(const std::string& text) const;

    // How many of them still have other lines than the file has there.
    std::size_t undecided(const std::string& text) const;

    // Forgets place `index` of now().
    void decide(const std::string& text, std::size_t index);

    // The places as they are, to be brought back once the buffer has the same text again.
    struct State {
        std::shared_ptr<const std::string> theirs;
        std::vector<LineSpan> lines;       // of `theirs`
        std::vector<CharacterSpan> places; // of the buffer
    };
    State state() const;
    void restore(const State& state);

    // The places were `before` when `edit` was made in the text of the buffer. The marks cannot
    // tell a line that came just before a place from one typed at its start, so the program's own
    // edits are followed here. `their_end`: the line of theirs() after the lines that the edit is
    // about, when it is about any.
    void follow(const State& before, const TextEdit& edit, std::optional<std::size_t> their_end);

private:
    struct Spot {
        LineSpan theirs;
        gtkx::ObjectPtr<GtkTextMark> begin;
        gtkx::ObjectPtr<GtkTextMark> end;
    };
    // now(), and for each of its places the spots that it is made of.
    struct Group {
        DiffPlace place;
        std::size_t first = 0;
        std::size_t last = 0; // not included
    };
    std::vector<Group> groups(const std::string& text) const;
    void drop(std::size_t first, std::size_t last);

    GtkTextBuffer* buffer_;
    std::shared_ptr<const std::string> theirs_;
    std::vector<Spot> spots_; // in order
};

} // namespace vermilion::ui
