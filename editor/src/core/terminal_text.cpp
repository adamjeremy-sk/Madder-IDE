// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Makes the control characters and the invalid bytes of a text visible before it is printed.

#include "core/terminal_text.h"

#include <glib.h>

#include <cstddef>
#include <cstdio>
#include <string>
#include <string_view>

namespace vermilion {

namespace {

// A C0 control character, DEL or a C1 control character.
bool is_control(gunichar c) {
    return c < 0x20 || c == 0x7f || (c >= 0x80 && c < 0xa0);
}

// Appends a backslash, u and the four hex digits of c.
void append_code(std::string& out, gunichar c) {
    char code[8];
    std::snprintf(code, sizeof code, "\\u%04x", static_cast<unsigned>(c));
    out += code;
}

// Appends a backslash, x and the two hex digits of byte.
void append_byte(std::string& out, unsigned char byte) {
    char code[8];
    std::snprintf(code, sizeof code, "\\x%02x", static_cast<unsigned>(byte));
    out += code;
}

} // namespace

std::string terminal_text(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char byte = static_cast<unsigned char>(text[i]);
        if (byte < 0x80) {
            if (is_control(byte)) {
                append_code(out, byte);
            } else {
                out += static_cast<char>(byte);
            }
            ++i;
            continue;
        }
        const char* start = text.data() + i;
        const gunichar c = g_utf8_get_char_validated(start, static_cast<gssize>(text.size() - i));
        if (c == static_cast<gunichar>(-1) || c == static_cast<gunichar>(-2)) {
            append_byte(out, byte);
            ++i;
            continue;
        }
        const std::size_t length = static_cast<std::size_t>(g_utf8_next_char(start) - start);
        if (is_control(c)) {
            append_code(out, c);
        } else {
            out.append(start, length);
        }
        i += length;
    }
    return out;
}

} // namespace vermilion
