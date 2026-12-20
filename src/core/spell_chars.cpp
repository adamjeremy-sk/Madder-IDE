// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The character classes of the spelling word rules, with a quick path for ASCII.

#include "core/spell_chars.h"

namespace vermilion::spell {

Char char_at(std::string_view text, std::size_t at) {
    const auto first = static_cast<unsigned char>(text[at]);
    if (first < 0x80) {
        return Char{first, 1};
    }
    const gunichar c =
        g_utf8_get_char_validated(text.data() + at, static_cast<gssize>(text.size() - at));
    if (c == static_cast<gunichar>(-1) || c == static_cast<gunichar>(-2)) {
        return Char{kNotText, 1};
    }
    return Char{c, static_cast<std::size_t>(g_unichar_to_utf8(c, nullptr))};
}

bool is_blank(gunichar c) {
    if (c < 0x80) {
        return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
    }
    return c != kNotText && g_unichar_isspace(c);
}

bool is_letter(gunichar c) {
    if (c < 0x80) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }
    return c != kNotText && g_unichar_isalpha(c);
}

bool is_mark(gunichar c) {
    return c >= 0x80 && c != kNotText && g_unichar_ismark(c);
}

bool is_digit(gunichar c) {
    if (c < 0x80) {
        return c >= '0' && c <= '9';
    }
    return c != kNotText && g_unichar_isdigit(c);
}

bool is_apostrophe(gunichar c) {
    return c == '\'' || c == kRightQuote;
}

bool is_capital(gunichar c) {
    return c != kNotText && (g_unichar_isupper(c) || g_unichar_istitle(c));
}

bool is_small(gunichar c) {
    return c != kNotText && g_unichar_islower(c);
}

} // namespace vermilion::spell
