// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// check_saved_file: read the file back, hash it, decode it and compare it with the saved text.

#include "core/saved_check.h"

#include <glib.h>

#include <cstddef>
#include <cstring>
#include <memory>
#include <vector>

#include "core/file_hash.h"
#include "core/regular_file.h"
#include "core/result.h"

namespace vermilion {

namespace {

constexpr std::size_t kBlockSize = 64 * 1024;

// The line end that `ending` stands for.
const char* line_end(LineEnding ending) {
    switch (ending) {
    case LineEnding::CrLf:
        return "\r\n";
    case LineEnding::Cr:
        return "\r";
    case LineEnding::Lf:
        return "\n";
    }
    return "\n";
}

// Decodes `bytes` from `encoding` to UTF-8 into `decoded`, giving false when they cannot be decoded
// (UTF-8 that is not valid, or bytes the converter refuses).
bool decode(const std::string& bytes, TextEncoding encoding, std::string& decoded) {
    if (encoding == TextEncoding::Utf8) {
        if (g_utf8_validate(bytes.data(), static_cast<gssize>(bytes.size()), nullptr) == FALSE) {
            return false;
        }
        decoded = bytes;
        return true;
    }
    gsize written = 0;
    GError* raw = nullptr;
    gchar* converted = g_convert(bytes.data(), static_cast<gssize>(bytes.size()), "UTF-8",
                                 charset_name(encoding), nullptr, &written, &raw);
    std::unique_ptr<GError, decltype(&g_error_free)> error(raw, &g_error_free);
    if (converted == nullptr) {
        return false;
    }
    std::unique_ptr<gchar, decltype(&g_free)> result(converted, &g_free);
    decoded.assign(result.get(), written);
    return true;
}

// Whether `bytes` are the beginning of `written` (UTF-8) in `encoding`. False as well for a text
// that the encoding cannot hold.
bool begins_with(const std::string& written, TextEncoding encoding, const std::string& bytes) {
    if (encoding == TextEncoding::Utf8) {
        return written.compare(0, bytes.size(), bytes) == 0;
    }
    gsize size = 0;
    gchar* converted = g_convert(written.data(), static_cast<gssize>(written.size()),
                                 charset_name(encoding), "UTF-8", nullptr, &size, nullptr);
    if (converted == nullptr) {
        return bytes.empty();
    }
    std::unique_ptr<gchar, decltype(&g_free)> result(converted, &g_free);
    return bytes.size() <= size && std::memcmp(converted, bytes.data(), bytes.size()) == 0;
}

} // namespace

std::string with_line_ending(const std::string& text, LineEnding ending) {
    const char* end = line_end(ending);
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\r') {
            out += end;
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            continue;
        }
        if (c == '\n') {
            out += end;
            continue;
        }
        out += c;
    }
    return out;
}

// The bytes are read whole: the save just wrote them, so they fit in memory as the text does.
SavedCheck check_saved_file(const std::string& path, const std::string& text,
                            const TextFormat& format) {
    SavedCheck check;
    RegularFile file;
    Status opened = file.open(path);
    if (!opened) {
        return check;
    }
    std::vector<char> block(kBlockSize);
    std::string bytes;
    bytes.reserve(file.size());
    for (;;) {
        Result<std::size_t> n = file.read(block.data(), block.size());
        if (!n) {
            return check;
        }
        if (n.value() == 0) {
            break;
        }
        bytes.append(block.data(), n.value());
    }
    check.readable = true;
    check.stamp.mtime_us = file.mtime_us();
    check.stamp.size = bytes.size();
    check.stamp.hash = hash_bytes(bytes.data(), bytes.size());
    std::string decoded;
    const std::string written = with_line_ending(text, format.line_ending);
    check.same = decode(bytes, format.encoding, decoded) && decoded == written;
    check.cut_off = !check.same && begins_with(written, format.encoding, bytes);
    return check;
}

} // namespace vermilion
