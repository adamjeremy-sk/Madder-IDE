// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The runs the spelling word rules pass over: escapes, printf conversions, braces, paths, e-mail
// addresses and www names.

#include "core/spell_skips.h"

#include <cstring>

#include "core/spell_chars.h"

namespace vermilion::spell {

namespace {

constexpr const char* kPrintfFlags = "-+ #0'";
constexpr const char* kPrintfLengths = "hlLqjzZt";
constexpr const char* kPrintfConversions = "diouxXeEfFgGaAcspnmCS";

bool is_ascii_hex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

bool is_ascii_digit(char c) {
    return c >= '0' && c <= '9';
}

// Whether `c` is one of the characters of `set` (never the NUL that ends it).
bool in_set(char c, const char* set) {
    return c != '\0' && std::strchr(set, c) != nullptr;
}

// A width or a precision: * or digits.
std::size_t skip_amount(std::string_view text, std::size_t at, std::size_t end) {
    if (at < end && text[at] == '*') {
        return at + 1;
    }
    while (at < end && is_ascii_digit(text[at])) {
        ++at;
    }
    return at;
}

} // namespace

std::size_t skip_escape(std::string_view text, std::size_t at, std::size_t end) {
    std::size_t next = at + 1;
    if (next >= end) {
        return next;
    }
    const Char escaped = char_at(text, next);
    next += escaped.size;
    if (escaped.c == 'x' || escaped.c == 'u' || escaped.c == 'U') {
        while (next < end && is_ascii_hex(text[next])) {
            ++next;
        }
    }
    return next;
}

std::size_t skip_conversion(std::string_view text, std::size_t at, std::size_t end) {
    std::size_t next = at + 1;
    if (next < end && text[next] == '%') {
        return next + 1;
    }
    std::size_t digits = next;
    while (digits < end && is_ascii_digit(text[digits])) {
        ++digits;
    }
    if (digits > next && digits < end && text[digits] == '$') {
        next = digits + 1;
    }
    while (next < end && in_set(text[next], kPrintfFlags)) {
        ++next;
    }
    next = skip_amount(text, next, end);
    if (next < end && text[next] == '.') {
        next = skip_amount(text, next + 1, end);
    }
    while (next < end && in_set(text[next], kPrintfLengths)) {
        ++next;
    }
    if (next < end && in_set(text[next], kPrintfConversions)) {
        return next + 1;
    }
    return at + 1;
}

std::size_t skip_braces(std::string_view text, std::size_t at, std::size_t end) {
    std::size_t next = at;
    if (text[next] == '$') {
        ++next;
        if (next >= end || text[next] != '{') {
            return at + 1;
        }
    }
    int depth = 0;
    for (; next < end; ++next) {
        if (text[next] == '{') {
            ++depth;
        } else if (text[next] == '}' && --depth == 0) {
            return next + 1;
        }
    }
    return at + 1;
}

bool is_path(std::string_view text, std::size_t at, std::size_t end) {
    return std::memchr(text.data() + at, '/', end - at) != nullptr;
}

// The @ is a single byte, so the character before it is found by stepping back over
// continuation bytes.
bool is_address(std::string_view text, std::size_t at, std::size_t end) {
    for (std::size_t here = at; here < end; ++here) {
        if (text[here] != '@' || here == at || here + 1 >= end) {
            continue;
        }
        std::size_t before = here - 1;
        while (before > at && (static_cast<unsigned char>(text[before]) & 0xC0) == 0x80) {
            --before;
        }
        const gunichar left = char_at(text, before).c;
        const gunichar right = char_at(text, here + 1).c;
        if ((is_letter(left) || is_digit(left)) && (is_letter(right) || is_digit(right))) {
            return true;
        }
    }
    return false;
}

bool starts_www(std::string_view text, std::size_t at, std::size_t end) {
    return end - at >= 4 && g_ascii_strncasecmp(text.data() + at, "www.", 4) == 0;
}

} // namespace vermilion::spell
