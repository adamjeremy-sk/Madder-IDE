// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The PNG images of the guard's tests, with PNG's CRC-32 worked out bit by bit.

#include "test_png.h"

#include <gio/gio.h>

#include <cstdint>

namespace guard_test {
namespace {

// PNG's CRC-32 (ISO 3309, reflected polynomial 0xedb88320) of `bytes`.
std::uint32_t crc_of(const std::string& bytes) {
    std::uint32_t crc = 0xffffffffu;
    for (const char byte : bytes) {
        crc ^= static_cast<unsigned char>(byte);
        for (int bit = 0; bit < 8; ++bit) {
            crc = (crc & 1u) != 0 ? (crc >> 1) ^ 0xedb88320u : crc >> 1;
        }
    }
    return crc ^ 0xffffffffu;
}

// `value` as four big-endian bytes.
std::string four_bytes(std::uint32_t value) {
    return {static_cast<char>(value >> 24), static_cast<char>(value >> 16),
            static_cast<char>(value >> 8), static_cast<char>(value)};
}

const std::string kNul(1, '\0');

} // namespace

const std::string kGdkPixbufThumbnail(
    "\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52\x00\x00\x00\x01\x00\x00"
    "\x00\x01\x08\x02\x00\x00\x00\x90\x77\x53\xde\x00\x00\x00\x03\x73\x42\x49\x54\x08\x08\x08"
    "\xdb\xe1\x4f\xe0\x00\x00\x00\x31\x74\x45\x58\x74\x54\x68\x75\x6d\x62\x3a\x3a\x55\x52\x49"
    "\x00\x66\x69\x6c\x65\x3a\x2f\x2f\x2f\x72\x75\x6e\x2f\x6d\x65\x64\x69\x61\x2f\x75\x2f\x30"
    "\x66\x33\x61\x37\x63\x31\x65\x2f\x61\x25\x32\x30\x62\x2e\x74\x78\x74\x80\xa4\xf4\x6c\x00"
    "\x00\x00\x17\x74\x45\x58\x74\x54\x68\x75\x6d\x62\x3a\x3a\x4d\x54\x69\x6d\x65\x00\x31\x37"
    "\x33\x34\x36\x35\x30\x30\x30\x30\x71\x0d\x24\xbd\x00\x00\x00\x0c\x49\x44\x41\x54\x08\x99"
    "\x63\xf8\xcf\xc0\x00\x00\x03\x01\x01\x00\x9c\xe3\xbf\x59\x00\x00\x00\x00\x49\x45\x4e\x44"
    "\xae\x42\x60\x82",
    180);

std::string png_chunk(const std::string& type, const std::string& data) {
    return four_bytes(static_cast<std::uint32_t>(data.size())) + type + data +
           four_bytes(crc_of(type + data));
}

std::string text_chunk(const std::string& keyword, const std::string& text) {
    return png_chunk("tEXt", keyword + kNul + text);
}

std::string international_chunk(const std::string& keyword, const std::string& text,
                                bool compressed) {
    const std::string flags = {compressed ? '\1' : '\0', '\0'};
    return png_chunk("iTXt", keyword + kNul + flags + "en" + kNul + kNul + text);
}

std::string zlib_of(const std::string& text) {
    g_autoptr(GZlibCompressor) zlib = g_zlib_compressor_new(G_ZLIB_COMPRESSOR_FORMAT_ZLIB, -1);
    std::string stream(text.size() + 1024, '\0');
    gsize read = 0;
    gsize written = 0;
    const GConverterResult result =
        g_converter_convert(G_CONVERTER(zlib), text.data(), text.size(), stream.data(),
                            stream.size(), G_CONVERTER_INPUT_AT_END, &read, &written, nullptr);
    stream.resize(result == G_CONVERTER_FINISHED ? written : 0);
    return stream;
}

std::string compressed_text_chunk(const std::string& keyword, const std::string& text) {
    return png_chunk("zTXt", keyword + kNul + kNul + zlib_of(text));
}

std::string png_image(const std::vector<std::string>& chunks) {
    // 1x1, 8 bits, RGB; then the image data gdk-pixbuf wrote for one red pixel.
    std::string image = std::string("\x89PNG\r\n\x1a\n", 8) +
                        png_chunk("IHDR", std::string("\0\0\0\1\0\0\0\1\x08\x02\0\0\0", 13));
    for (const std::string& chunk : chunks) {
        image += chunk;
    }
    return image +
           png_chunk("IDAT", std::string("\x08\x99\x63\xf8\xcf\xc0\0\0\x03\x01\x01\0", 12)) +
           png_chunk("IEND", "");
}

std::string thumbnail_of(const std::string& uri) {
    return png_image({text_chunk("Thumb::URI", uri), text_chunk("Thumb::MTime", "1734650000")});
}

} // namespace guard_test
