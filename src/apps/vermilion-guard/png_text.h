// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The text chunks of a PNG image, read from its first bytes within fixed bounds, so that the
// guard can learn which file a thumbnail shows (its Thumb::URI) from any file at all.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace vermilion {

// The most bytes of an image that png_text() looks at (a thumbnail's largest), the most chunks it
// reads (a large image's data comes in many), and the most texts it gives.
inline constexpr std::size_t kPngLookedAt = 16 * 1024 * 1024;
inline constexpr int kPngChunks = 4096;
inline constexpr std::size_t kPngTexts = 64;
// The most bytes a compressed text may inflate to.
inline constexpr std::size_t kPngInflatedLimit = 64 * 1024;

// One text chunk: its keyword ("Thumb::URI") and its text, both as the bytes stand (Latin-1 in
// tEXt and zTXt, UTF-8 in iTXt), inflated when it was compressed.
struct PngText {
    std::string keyword;
    std::string text;
};

// The text chunks of the PNG image that `bytes` begins, in their order: each tEXt, zTXt and iTXt,
// compressed or not (Qt compresses every text of 40 characters or more, so a thumbnail KDE wrote
// has its Thumb::URI in a zTXt), before and after the image's data (IDAT). Only the first
// kPngLookedAt bytes, kPngChunks chunks and kPngTexts texts are read, and reading stops at IEND.
// Each chunk's length is checked against the bytes left: a chunk that runs past
// them ends the reading, and the chunks before it are given. A chunk with no keyword of 1 to 79
// bytes ended by a NUL is passed over, and so is a compressed text that is not one whole zlib
// stream of PNG's method 0 or that would inflate to more than kPngInflatedLimit bytes (inflating
// stops there, so a small chunk can never make a large text). Bytes that do not begin with PNG's
// signature give none. The chunks' checksums are not looked at. Never fails, whatever the bytes.
std::vector<PngText> png_text(std::string_view bytes);

} // namespace vermilion
