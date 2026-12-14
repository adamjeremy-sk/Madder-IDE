// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Text for a terminal: control characters made visible, so that a file name printed on the
// terminal cannot send it escape codes (LB-6).

#pragma once

#include <string>
#include <string_view>

namespace vermilion {

// `text` as it is safe to print on a terminal. Every C0 control character (U+0000 to U+001F, the
// tab and the line feed included, since each message is one line), DEL (U+007F) and every C1
// control character (U+0080 to U+009F) becomes a backslash, `u` and four lowercase hex digits, as
// GLib writes the control characters of its own log lines (ESC becomes the six characters
// backslash, u, 0, 0, 1, b). A byte that does not belong to valid UTF-8 becomes a backslash, `x`
// and two lowercase hex digits. Everything else, a backslash included, is kept as it is. The
// caller adds the line feed after it.
std::string terminal_text(std::string_view text);

} // namespace vermilion
