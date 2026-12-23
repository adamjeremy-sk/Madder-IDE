// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// PNG's text chunks read chunk by chunk, every length checked before the bytes it names, and
// compressed texts inflated within a limit.

#include "apps/vermilion-guard/png_text.h"

#include <gio/gio.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace vermilion {
namespace {

// The eight bytes every PNG image begins with.
constexpr std::string_view kSignature("\x89PNG\r\n\x1a\n", 8);
// A chunk's length (4 bytes), type (4) and checksum (4), around its data.
constexpr std::size_t kChunkFrame = 12;
// The longest keyword PNG allows.
constexpr std::size_t kLongestKeyword = 79;

// The big-endian number of the four bytes at `at` of `bytes`.
std::uint32_t number_at(std::string_view bytes, std::size_t at) {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) {
        value = (value << 8) | static_cast<unsigned char>(bytes[at + i]);
    }
    return value;
}

// The keyword of a text chunk's `data` and all after its NUL; none when the keyword is empty,
// longer than PNG allows or not ended by a NUL.
std::optional<PngText> keyword_and_rest(std::string_view data) {
    const std::size_t nul = data.find('\0');
    if (nul == std::string_view::npos || nul == 0 || nul > kLongestKeyword) {
        return std::nullopt;
    }
    return PngText{std::string(data.substr(0, nul)), std::string(data.substr(nul + 1))};
}

// What the zlib stream `stream` inflates to; none when it is not one whole stream or would give
// more than kPngInflatedLimit bytes. GIO's decompressor is given room for one byte more than the
// limit, so inflating stops as soon as a text is too long.
std::optional<std::string> inflated(std::string_view stream) {
    g_autoptr(GZlibDecompressor) zlib = g_zlib_decompressor_new(G_ZLIB_COMPRESSOR_FORMAT_ZLIB);
    std::string text(kPngInflatedLimit + 1, '\0');
    std::size_t taken = 0;
    std::size_t given = 0;
    for (;;) {
        gsize read = 0;
        gsize written = 0;
        const GConverterResult result = g_converter_convert(
            G_CONVERTER(zlib), stream.data() + taken, stream.size() - taken, text.data() + given,
            text.size() - given, G_CONVERTER_INPUT_AT_END, &read, &written, nullptr);
        taken += read;
        given += written;
        if (result == G_CONVERTER_FINISHED && given <= kPngInflatedLimit) {
            text.resize(given);
            return text;
        }
        if (result != G_CONVERTER_CONVERTED || given > kPngInflatedLimit ||
            (read == 0 && written == 0)) {
            return std::nullopt;
        }
    }
}

// A text chunk's keyword and text when its compression flag `flag` (1: compressed) and method
// (0: zlib's deflate) say how `text` is kept; none when they name nothing PNG has.
std::optional<PngText> unpacked(PngText found, char flag, char method, std::string_view text) {
    if (flag == '\0') {
        found.text = std::string(text);
        return found;
    }
    std::optional<std::string> whole =
        flag == '\1' && method == '\0' ? inflated(text) : std::nullopt;
    if (!whole) {
        return std::nullopt;
    }
    found.text = std::move(*whole);
    return found;
}

// A zTXt chunk's keyword and text: after the keyword, the method, then the compressed text.
std::optional<PngText> compressed_text(std::string_view data) {
    std::optional<PngText> found = keyword_and_rest(data);
    if (!found || found->text.empty()) {
        return std::nullopt;
    }
    const std::string rest = std::move(found->text);
    return unpacked(std::move(*found), '\1', rest[0], std::string_view(rest).substr(1));
}

// An iTXt chunk's keyword and text: after the keyword, the compression flag (0: none, 1: zlib),
// the method, the language and the translated keyword, each of the last two ended by a NUL.
std::optional<PngText> international_text(std::string_view data) {
    std::optional<PngText> found = keyword_and_rest(data);
    if (!found || found->text.size() < 2) {
        return std::nullopt;
    }
    const std::string rest = std::move(found->text);
    const std::string_view after = std::string_view(rest).substr(2);
    const std::size_t language = after.find('\0');
    const std::size_t translated =
        language == std::string_view::npos ? language : after.find('\0', language + 1);
    if (translated == std::string_view::npos) {
        return std::nullopt;
    }
    return unpacked(std::move(*found), rest[0], rest[1], after.substr(translated + 1));
}

} // namespace

std::vector<PngText> png_text(std::string_view bytes) {
    std::vector<PngText> found;
    bytes = bytes.substr(0, std::min(bytes.size(), kPngLookedAt));
    if (bytes.substr(0, kSignature.size()) != kSignature) {
        return found;
    }
    std::size_t at = kSignature.size();
    for (int chunk = 0;
         chunk < kPngChunks && found.size() < kPngTexts && bytes.size() - at >= kChunkFrame;
         ++chunk) {
        const std::uint32_t length = number_at(bytes, at);
        const std::string_view type = bytes.substr(at + 4, 4);
        if (type == "IEND" || length > bytes.size() - at - kChunkFrame) {
            break;
        }
        const std::string_view data = bytes.substr(at + 8, length);
        std::optional<PngText> text;
        if (type == "tEXt") {
            text = keyword_and_rest(data);
        } else if (type == "zTXt") {
            text = compressed_text(data);
        } else if (type == "iTXt") {
            text = international_text(data);
        }
        if (text) {
            found.push_back(std::move(*text));
        }
        at += kChunkFrame + length;
    }
    return found;
}

} // namespace vermilion
