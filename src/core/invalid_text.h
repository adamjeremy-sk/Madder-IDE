// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The text of a file whose bytes are partly invalid in its encoding, for a loader that shows what
// is invalid as escapes instead of failing.

#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "core/text_format.h"

namespace vermilion {

// The editor's loader shows bytes that are not valid UTF-8 as escapes ("\FF"), but it fails on a
// file in another encoding at the first bytes that are not valid there, and shows nothing (LB-17).
//
// When part of `bytes` is not valid in `encoding`, this gives their text in UTF-8, with each such
// part as bytes that UTF-8 forbids, so that the loader shows them as escapes:
// - Windows-1252: the bytes 81, 8D, 8F, 90 and 9D, which it leaves undefined, stay as they are;
// - UTF-16: half a surrogate pair on its own becomes the three bytes that UTF-8's pattern gives its
//   number (ED A0 80 for D800, ED BF BF for DFFF), since its own two bytes could pass for text.
// In UTF-16 a byte left over at the end is then added as it is. A byte-order mark is text like any
// other (U+FEFF), and so are NUL and the line endings.
//
// Nothing when no part is invalid in that way: the loader converts the bytes itself then. Always
// nothing for UTF-8, whose invalid bytes the loader shows already, and for Latin-1, where every
// byte is valid. A last byte without its pair does not count: the loader shows it as an escape.
std::optional<std::string> text_with_invalid_parts(std::string_view bytes, TextEncoding encoding);

} // namespace vermilion
