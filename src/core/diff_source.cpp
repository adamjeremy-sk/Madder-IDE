// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One side of a comparison as a text: the limits, then UTF-8 with every line ending made LF.

#include "core/diff_source.h"

#include <glib.h>

#include <algorithm>
#include <memory>
#include <utility>

#include "core/text_scan.h"

namespace vermilion {

namespace {

// A copy of `text` in which every CR LF pair and every lone CR becomes one LF; every other byte is
// copied as it is.
std::string lf_endings(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '\r') {
            out += '\n';
            if (i + 1 < text.size() && text[i + 1] == '\n') {
                ++i;
            }
            continue;
        }
        out += c;
    }
    return out;
}

// The number of lines of an LF text: the LF bytes, plus one when the text is not empty and its last
// byte is not an LF.
std::size_t line_count(std::string_view text) {
    if (text.empty()) {
        return 0;
    }
    std::size_t count = static_cast<std::size_t>(std::count(text.begin(), text.end(), '\n'));
    if (text.back() != '\n') {
        ++count;
    }
    return count;
}

// The most code points on one line of an LF UTF-8 text: a code point is a byte that is not a
// continuation byte.
std::uint64_t longest_line(std::string_view text) {
    std::uint64_t best = 0;
    std::uint64_t current = 0;
    for (const char c : text) {
        if (c == '\n') {
            if (current > best) {
                best = current;
            }
            current = 0;
            continue;
        }
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++current;
        }
    }
    if (current > best) {
        best = current;
    }
    return best;
}

// Decode `bytes` in `encoding` to UTF-8, giving false when it fails. UTF-8 is copied once it is
// checked: a file with a byte-order mark counts as UTF-8 for the scanner even when it is not valid,
// and a text buffer takes no text that is not. A null result means it failed; on success the
// result is exactly `written` bytes.
bool decode(std::string_view bytes, TextEncoding encoding, std::string& out) {
    if (encoding == TextEncoding::Utf8) {
        if (g_utf8_validate_len(bytes.data(), bytes.size(), nullptr) == FALSE) {
            return false;
        }
        out.assign(bytes.data(), bytes.size());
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
    out.assign(result.get(), written);
    return true;
}

// Count the lines of the LF text into `side.lines`; more than kDiffMaxLines sets TooManyLines and
// keeps no text; otherwise move the text into `side.text`.
void keep_text(DiffSide& side, std::string text) {
    side.lines = line_count(text);
    if (side.lines > kDiffMaxLines) {
        side.problem = SideProblem::TooManyLines;
        return;
    }
    side.text = std::move(text);
}

} // namespace

DiffSide side_from_file(std::string_view bytes, std::uint64_t long_line_limit) {
    DiffSide side;
    side.size = bytes.size();
    if (side.size > kDiffMaxBytes) {
        side.problem = SideProblem::TooLarge;
        return side;
    }

    TextScanner scanner;
    scanner.feed(bytes.data(), bytes.size());
    const ScanResult scan = scanner.finish();
    side.format = scan.format;
    side.mixed_line_endings = scan.mixed_line_endings;
    side.longest_line = scan.longest_line;

    if (scan.binary) {
        side.problem = SideProblem::Binary;
        return side;
    }
    if (scan.longest_line > long_line_limit) {
        side.problem = SideProblem::LongLine;
        return side;
    }

    std::string decoded;
    if (!decode(bytes, scan.format.encoding, decoded)) {
        side.problem = SideProblem::CannotDecode;
        return side;
    }

    keep_text(side, lf_endings(decoded));
    return side;
}

DiffSide side_from_text(std::string_view utf8, const TextFormat& format, bool mixed_line_endings,
                        std::uint64_t long_line_limit) {
    DiffSide side;
    side.size = utf8.size();
    side.format = format;
    side.mixed_line_endings = mixed_line_endings;
    if (side.size > kDiffMaxBytes) {
        side.problem = SideProblem::TooLarge;
        return side;
    }

    std::string lf = lf_endings(utf8);
    side.longest_line = longest_line(lf);
    if (side.longest_line > long_line_limit) {
        side.problem = SideProblem::LongLine;
        return side;
    }

    keep_text(side, std::move(lf));
    return side;
}

} // namespace vermilion
