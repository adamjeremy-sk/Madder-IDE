// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The misspelt words of a piece of a document: its checked regions split into words and asked of
// a dictionary, in characters, as a text buffer counts.

#pragma once

#include <cstddef>
#include <functional>
#include <string_view>
#include <vector>

#include "core/spell_words.h"

namespace vermilion {

// The characters [begin, end) of a piece of text (characters, not bytes: GtkTextBuffer's offsets).
struct CharRange {
    std::size_t begin = 0;
    std::size_t end = 0;
};

inline bool operator==(const CharRange& a, const CharRange& b) {
    return a.begin == b.begin && a.end == b.end;
}

// The words of `text` (UTF-8) inside `regions` (character ranges of it, in order, not overlapping;
// a range past the end is cut there) that `known` does not know, by `rules` (spell_words() over
// each region on its own, so a word never runs from one region into the next), as character
// ranges of `text`, in order. `stop` is asked before each region and after every 256 words; once
// it answers true, what was found so far is returned. Runs on any thread: `known` is called on the
// thread that calls this.
std::vector<CharRange> misspelt_in(std::string_view text, const std::vector<CharRange>& regions,
                                   SpellRules rules,
                                   const std::function<bool(std::string_view)>& known,
                                   const std::function<bool()>& stop);

} // namespace vermilion
