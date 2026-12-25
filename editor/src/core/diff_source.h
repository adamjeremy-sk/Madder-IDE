// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One side of a comparison as a text: the limits, then UTF-8 with every line ending made LF.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "core/external_change.h"
#include "core/text_format.h"

namespace vermilion {

// The most bytes one side may hold: the size above which the editor stops reloading by itself.
inline constexpr std::uint64_t kDiffMaxBytes = kLargeFileBytes;

// The most lines one side may hold.
inline constexpr std::size_t kDiffMaxLines = 1000000;

// Why a side cannot be compared. The checks run in this order and the first one that fails
// decides.
enum class SideProblem {
    None,
    TooLarge,     // more than kDiffMaxBytes bytes
    Binary,       // a file that looks binary (ScanResult::binary)
    LongLine,     // a line longer than the long-line limit of Settings
    CannotDecode, // a file whose bytes are not valid in its encoding
    TooManyLines, // more than kDiffMaxLines lines
};

struct DiffSide {
    SideProblem problem = SideProblem::None;
    // UTF-8, every line ending (LF, CR LF, a lone CR) made LF. A byte-order mark stays at the start
    // as U+FEFF, as the editor holds it. Empty unless `problem` is None.
    std::string text;
    // How the side is stored: encoding, byte-order mark and the majority line ending.
    TextFormat format;
    bool mixed_line_endings = false;
    std::uint64_t size = 0;         // the bytes given
    std::uint64_t longest_line = 0; // characters on the longest line, once measured
    std::size_t lines = 0;          // lines of `text` (a last line without LF counts), once counted
};

// A file's bytes, read the way an open reads them. More than kDiffMaxBytes bytes: TooLarge (nothing
// else is looked at). Then a TextScanner over all the bytes gives `format`, `mixed_line_endings`
// and `longest_line`: Binary, then LongLine (more than `long_line_limit` characters, counted as
// ScanResult counts them). Then the bytes are decoded from the scanned encoding to UTF-8:
// CannotDecode when that fails. Then the line endings are made LF and the lines counted:
// TooManyLines.
DiffSide side_from_file(std::string_view bytes, std::uint64_t long_line_limit);

// The text a document holds, in UTF-8 as the editor gives it, with the document's own format and
// mixed flag (kept as given). More than kDiffMaxBytes bytes: TooLarge. Then the line endings are
// made LF; `longest_line` is the most code points between two LFs: LongLine; then the lines are
// counted: TooManyLines. Nothing is decoded and nothing is binary.
DiffSide side_from_text(std::string_view utf8, const TextFormat& format, bool mixed_line_endings,
                        std::uint64_t long_line_limit);

} // namespace vermilion
