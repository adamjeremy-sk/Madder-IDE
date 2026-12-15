// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for text_with_invalid_parts(): what counts as invalid in Windows-1252 and UTF-16, the bytes
// it becomes, and the rest of the text against GLib's own conversion (LB-17).

#include <gtest/gtest.h>

#include <glib.h>

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "core/invalid_text.h"
#include "core/text_format.h"

namespace {

using vermilion::text_with_invalid_parts;
using vermilion::TextEncoding;
using Text = std::optional<std::string>;

// A literal with its NUL bytes, without the one at its end.
template <std::size_t N>
std::string_view raw(const char (&literal)[N]) {
    return std::string_view(literal, N - 1);
}

// The bytes in UTF-8 as GLib converts them, or "" when it refuses them.
std::string by_glib(std::string_view bytes, TextEncoding encoding) {
    gsize written = 0;
    std::unique_ptr<gchar, decltype(&g_free)> text(
        g_convert(bytes.data(), static_cast<gssize>(bytes.size()), "UTF-8",
                  vermilion::charset_name(encoding), nullptr, &written, nullptr),
        &g_free);
    return text ? std::string(text.get(), written) : std::string();
}

TEST(InvalidText, ValidBytesGiveNothing) {
    EXPECT_EQ(text_with_invalid_parts("", TextEncoding::Utf16Le), std::nullopt);
    EXPECT_EQ(text_with_invalid_parts("", TextEncoding::Windows1252), std::nullopt);
    EXPECT_EQ(text_with_invalid_parts(raw("\xFF\xFE"
                                          "a\0\0\0\x3D\xD8\x00\xDE"),
                                      TextEncoding::Utf16Le),
              std::nullopt);
    EXPECT_EQ(text_with_invalid_parts("caf\xE9 \x80 \x9F\r\n", TextEncoding::Windows1252),
              std::nullopt);
    // A last byte without its pair is the loader's to show.
    EXPECT_EQ(text_with_invalid_parts(raw("a\0b"), TextEncoding::Utf16Le), std::nullopt);
    EXPECT_EQ(text_with_invalid_parts("\xD8", TextEncoding::Utf16Be), std::nullopt);
}

TEST(InvalidText, Utf8AndLatin1AreLeftToTheLoader) {
    EXPECT_EQ(text_with_invalid_parts("a\xFF\x81", TextEncoding::Utf8), std::nullopt);
    EXPECT_EQ(text_with_invalid_parts("a\xFF\x81", TextEncoding::Latin1), std::nullopt);
}

TEST(InvalidText, HalfAPairIsThreeForbiddenBytes) {
    EXPECT_EQ(text_with_invalid_parts(raw("a\0\x00\xD8"
                                          "b\0"),
                                      TextEncoding::Utf16Le),
              Text("a\xED\xA0\x80"
                   "b"));
    EXPECT_EQ(text_with_invalid_parts(raw("\0a\xDF\xFF\0b"), TextEncoding::Utf16Be),
              Text("a\xED\xBF\xBF"
                   "b"));
    EXPECT_EQ(text_with_invalid_parts(raw("\xDB\xFF"), TextEncoding::Utf16Be),
              Text("\xED\xAF\xBF"));
    EXPECT_EQ(text_with_invalid_parts(raw("\xDC\x00"), TextEncoding::Utf16Be),
              Text("\xED\xB0\x80"));
}

TEST(InvalidText, AHalfBesideAWholePairStaysAlone) {
    // high, high, low: the first stands alone and the other two are one character.
    EXPECT_EQ(text_with_invalid_parts(raw("\xD8\x00\xD8\x3D\xDE\x00"), TextEncoding::Utf16Be),
              Text("\xED\xA0\x80\xF0\x9F\x98\x80"));
    // high, low, low: the last stands alone.
    EXPECT_EQ(text_with_invalid_parts(raw("\xD8\x3D\xDE\x00\xDE\x00"), TextEncoding::Utf16Be),
              Text("\xF0\x9F\x98\x80\xED\xB8\x80"));
    // low, low: the first low one, DC00, begins no pair either.
    EXPECT_EQ(text_with_invalid_parts(raw("\xDC\x00\xDC\x01"), TextEncoding::Utf16Be),
              Text("\xED\xB0\x80\xED\xB0\x81"));
    // low, high: two halves in the wrong order.
    EXPECT_EQ(text_with_invalid_parts(raw("\xDE\x00\xD8\x3D"), TextEncoding::Utf16Be),
              Text("\xED\xB8\x80\xED\xA0\xBD"));
}

TEST(InvalidText, TheRestOfTheUtf16TextStays) {
    EXPECT_EQ(text_with_invalid_parts(raw("\xFF\xFE\x00\xDC\0\0\r\0\n\0\xE9\0\xAC\x20z"),
                                      TextEncoding::Utf16Le),
              Text(std::string(raw("\xEF\xBB\xBF\xED\xB0\x80\0\r\n\xC3\xA9\xE2\x82\xACz"))));
}

TEST(InvalidText, UndefinedWindows1252BytesStay) {
    EXPECT_EQ(
        text_with_invalid_parts("\x81 \x8D \x8F \x90 \x9D \x80\xE9\n", TextEncoding::Windows1252),
        Text("\x81 \x8D \x8F \x90 \x9D \xE2\x82\xAC\xC3\xA9\n"));
}

// Every other byte of Windows-1252, beside an undefined one, as GLib converts it.
TEST(InvalidText, EveryDefinedWindows1252ByteIsAsGLibHasIt) {
    for (int value = 0; value < 256; ++value) {
        const std::string one(1, static_cast<char>(value));
        const std::string expected = by_glib(one, TextEncoding::Windows1252);
        const Text got = text_with_invalid_parts(one + "\x81", TextEncoding::Windows1252);
        ASSERT_TRUE(got.has_value());
        EXPECT_EQ(*got, (expected.empty() ? one : expected) + "\x81") << value;
    }
}

// Every character up to FFFF and some beyond, beside half a pair, as GLib converts it.
TEST(InvalidText, EveryUtf16CharacterIsAsGLibHasIt) {
    for (unsigned code = 0; code < 0x110000; code += code < 0x10000 ? 1 : 0x3FF) {
        if (code >= 0xD800 && code <= 0xDFFF) {
            continue;
        }
        std::string bytes;
        const auto unit = [&bytes](unsigned value) {
            bytes.push_back(static_cast<char>(value >> 8));
            bytes.push_back(static_cast<char>(value & 0xFF));
        };
        if (code < 0x10000) {
            unit(code);
        } else {
            unit(0xD800 + ((code - 0x10000) >> 10));
            unit(0xDC00 + ((code - 0x10000) & 0x3FF));
        }
        gchar utf8[6];
        const std::string expected(utf8, static_cast<std::size_t>(g_unichar_to_utf8(code, utf8)));
        const Text got =
            text_with_invalid_parts(bytes + std::string("\xDC\x00", 2), TextEncoding::Utf16Be);
        ASSERT_EQ(got, Text(expected + "\xED\xB0\x80")) << code;
    }
}

// What it gives for invalid bytes is never valid UTF-8, or the loader would show nothing odd.
TEST(InvalidText, TheResultIsNeverValidUtf8) {
    for (const std::string_view bytes :
         {raw("\xD8\x00"), raw("\0a\xDC\x80\0b"), raw("\xDB\xFF\0\0")}) {
        const Text got = text_with_invalid_parts(bytes, TextEncoding::Utf16Be);
        ASSERT_TRUE(got.has_value());
        EXPECT_FALSE(g_utf8_validate(got->data(), static_cast<gssize>(got->size()), nullptr));
    }
    for (const char* bytes : {"\x81", "\xC3\x81", "\xE2\x8D\x90", "a\x9D"}) {
        const Text got = text_with_invalid_parts(bytes, TextEncoding::Windows1252);
        ASSERT_TRUE(got.has_value());
        EXPECT_FALSE(g_utf8_validate(got->data(), static_cast<gssize>(got->size()), nullptr));
    }
}

} // namespace
