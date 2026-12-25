// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The words of a text that spell checking looks at, by the rules for code or for prose.

#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace vermilion {

// Which rules split a text: Code for the comments and strings of a programming language (the
// "Source" and "Script" sections of GtkSourceView's languages), Text for prose (plain text and
// the other sections, Markdown among them).
enum class SpellRules { Code, Text };

// One word to check: the bytes [begin, end) of the text, in UTF-8.
struct SpellWord {
    std::size_t begin = 0;
    std::size_t end = 0;
};

inline bool operator==(const SpellWord& a, const SpellWord& b) {
    return a.begin == b.begin && a.end == b.end;
}

// The words of `text` (UTF-8) to check, in their order (LB-34, decision 3).
// - A word is a run of letters (a combining mark after a letter belongs to it), with an apostrophe
//   (' or U+2019) kept inside when a letter stands on each side of it; anything else ends a word.
// - Both rules skip: an escape (a backslash and the character after it, and after \x, \u or \U
//   the hexadecimal digits that follow); a piece (the text between two blanks) that holds a / (a
//   path, and so every URL with a scheme, which holds ://); a piece with an @ that has a letter or
//   digit on each side (an e-mail address); and from a word that begins with "www." (any case)
//   to the end of its piece.
// - Code also skips whole a name (a run of letters, digits and underscores, with an apostrophe
//   between letters and single dots between its parts kept inside) that holds an underscore, a
//   digit, a dot (main.cpp, std.io, e.g.) or a capital right after a small letter (CamelCase,
//   iOS), or that has capitals and no small letter (NULL, TODO, I); a printf conversion (%s,
//   %-5.2f, %1$d, %zu, %%); and {...} or ${...} without a blank inside.
// - Text keeps everything else: in snake_case, file2 or main.cpp the runs of letters are words.
// Bytes that are not UTF-8 count as neither letters nor blanks. Blanks are the white space of
// Unicode (g_unichar_isspace), the no-break space among them.
std::vector<SpellWord> spell_words(std::string_view text, SpellRules rules);

} // namespace vermilion
