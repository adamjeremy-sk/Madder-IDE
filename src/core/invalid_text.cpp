// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Converts Windows-1252 and UTF-16 to UTF-8 by hand, with what is invalid there as bytes that UTF-8
// forbids.

#include "core/invalid_text.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace vermilion {

namespace {

// The characters of the bytes 80 to 9F in Windows-1252; 0 for the five it leaves undefined.
constexpr std::array<std::uint16_t, 32> kWindows1252 = {
    0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
    0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
    0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178};

// The UTF-8 pattern of a number up to 10FFFF, also for half a surrogate pair, which UTF-8 forbids.
void append_utf8(std::string& out, std::uint32_t code) {
    const auto byte = [&out](std::uint32_t value) { out.push_back(static_cast<char>(value)); };
    if (code < 0x80) {
        byte(code);
    } else if (code < 0x800) {
        byte(0xC0 | (code >> 6));
        byte(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
        byte(0xE0 | (code >> 12));
        byte(0x80 | ((code >> 6) & 0x3F));
        byte(0x80 | (code & 0x3F));
    } else {
        byte(0xF0 | (code >> 18));
        byte(0x80 | ((code >> 12) & 0x3F));
        byte(0x80 | ((code >> 6) & 0x3F));
        byte(0x80 | (code & 0x3F));
    }
}

bool undefined_in_1252(unsigned char byte) {
    return byte >= 0x80 && byte < 0xA0 && kWindows1252[byte - 0x80] == 0;
}

std::optional<std::string> from_windows_1252(std::string_view bytes) {
    bool invalid = false;
    for (const char c : bytes) {
        invalid = invalid || undefined_in_1252(static_cast<unsigned char>(c));
    }
    if (!invalid) {
        return std::nullopt;
    }
    std::string out;
    out.reserve(bytes.size() + bytes.size() / 8);
    for (const char c : bytes) {
        const unsigned char byte = static_cast<unsigned char>(c);
        if (undefined_in_1252(byte)) {
            out.push_back(c);
        } else if (byte >= 0x80 && byte < 0xA0) {
            append_utf8(out, kWindows1252[byte - 0x80]);
        } else {
            append_utf8(out, byte);
        }
    }
    return out;
}

// One character of UTF-16, or half a surrogate pair on its own.
struct Utf16Step {
    std::uint32_t code = 0;
    std::size_t units = 1; // 2 for a whole pair
    bool alone = false;    // half a pair
};

std::uint32_t unit_at(std::string_view bytes, std::size_t unit, bool big_endian) {
    const std::uint32_t first = static_cast<unsigned char>(bytes[unit * 2]);
    const std::uint32_t second = static_cast<unsigned char>(bytes[unit * 2 + 1]);
    return big_endian ? (first << 8) | second : (second << 8) | first;
}

Utf16Step step_at(std::string_view bytes, std::size_t unit, bool big_endian) {
    Utf16Step step;
    step.code = unit_at(bytes, unit, big_endian);
    if (step.code < 0xD800 || step.code > 0xDFFF) {
        return step;
    }
    if (step.code < 0xDC00 && unit + 1 < bytes.size() / 2) {
        const std::uint32_t low = unit_at(bytes, unit + 1, big_endian);
        if (low >= 0xDC00 && low <= 0xDFFF) {
            step.code = 0x10000 + ((step.code - 0xD800) << 10) + (low - 0xDC00);
            step.units = 2;
            return step;
        }
    }
    step.alone = true;
    return step;
}

std::optional<std::string> from_utf16(std::string_view bytes, bool big_endian) {
    const std::size_t units = bytes.size() / 2;
    bool invalid = false;
    for (std::size_t i = 0; i < units && !invalid;) {
        const Utf16Step step = step_at(bytes, i, big_endian);
        invalid = step.alone;
        i += step.units;
    }
    if (!invalid) {
        return std::nullopt;
    }
    std::string out;
    out.reserve(bytes.size());
    for (std::size_t i = 0; i < units;) {
        const Utf16Step step = step_at(bytes, i, big_endian);
        append_utf8(out, step.code);
        i += step.units;
    }
    if (bytes.size() % 2 != 0) {
        out.push_back(bytes.back());
    }
    return out;
}

} // namespace

std::optional<std::string> text_with_invalid_parts(std::string_view bytes, TextEncoding encoding) {
    switch (encoding) {
    case TextEncoding::Windows1252:
        return from_windows_1252(bytes);
    case TextEncoding::Utf16Le:
        return from_utf16(bytes, false);
    case TextEncoding::Utf16Be:
        return from_utf16(bytes, true);
    case TextEncoding::Utf8:
    case TextEncoding::Latin1:
        break;
    }
    return std::nullopt;
}

} // namespace vermilion
