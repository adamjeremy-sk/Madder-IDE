// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// PNG images built in code for the guard's tests: chunks with their checksums, text chunks, a
// thumbnail as freedesktop's spec has it, and one gdk-pixbuf wrote.

#pragma once

#include <string>
#include <vector>

namespace guard_test {

// A thumbnail of file:///run/media/u/0f3a7c1e/a%20b.txt as gdk-pixbuf 2.42.10 saved it
// (gdk_pixbuf_save_to_buffer with tEXt::Thumb::URI and tEXt::Thumb::MTime): IHDR, sBIT, the two
// tEXt chunks, IDAT, IEND; 180 bytes.
extern const std::string kGdkPixbufThumbnail;

// The chunk of type `type` (4 letters) holding `data`, with its length and checksum.
std::string png_chunk(const std::string& type, const std::string& data);

// A tEXt chunk: `keyword`, a NUL, `text`.
std::string text_chunk(const std::string& keyword, const std::string& text);

// An iTXt chunk: `keyword`, a NUL, the compression flag (1 when `compressed`), method 0, the
// language "en", a NUL, the translated keyword (empty), a NUL, `text`.
std::string international_chunk(const std::string& keyword, const std::string& text,
                                bool compressed = false);

// `text` as one zlib stream (GIO's compressor, zlib's default level, as Qt's PNG writer uses).
std::string zlib_of(const std::string& text);

// A zTXt chunk as Qt writes a text of 40 characters or more: `keyword`, a NUL, method 0, `text`
// compressed.
std::string compressed_text_chunk(const std::string& keyword, const std::string& text);

// A 1x1 image: the signature, IHDR, `chunks` as given, IDAT, IEND.
std::string png_image(const std::vector<std::string>& chunks);

// A thumbnail of the file at `uri`: Thumb::URI and Thumb::MTime in tEXt chunks.
std::string thumbnail_of(const std::string& uri);

} // namespace guard_test
