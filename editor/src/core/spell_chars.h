// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The characters of a text as the spelling word rules see them: letters, marks, digits, blanks.

#pragma once

#include <glib.h>

#include <cstddef>
#include <string_view>

namespace vermilion::spell {

// The code point given for a byte that is not UTF-8.
inline constexpr gunichar kNotText = 0xFFFFFFFF;

// ’ (U+2019), the typographic apostrophe.
inline constexpr gunichar kRightQuote = 0x2019;

// One character of a text: its code point (kNotText for a byte that is not UTF-8, which then is
// one byte long) and its length in bytes.
struct Char {
    gunichar c = kNotText;
    std::size_t size = 1;
};

// The character that starts at byte `at` of `text` (at < text.size()).
Char char_at(std::string_view text, std::size_t at);

// White space of Unicode (g_unichar_isspace), the no-break space among them.
bool is_blank(gunichar c);
// A letter of any script (g_unichar_isalpha).
bool is_letter(gunichar c);
// A combining mark (g_unichar_ismark); never ASCII.
bool is_mark(gunichar c);
// A decimal digit of any script (g_unichar_isdigit).
bool is_digit(gunichar c);
// ' or U+2019.
bool is_apostrophe(gunichar c);
// A capital or title-case letter.
bool is_capital(gunichar c);
// A small (lower-case) letter.
bool is_small(gunichar c);

} // namespace vermilion::spell
