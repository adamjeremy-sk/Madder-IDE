// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Whether a text is indented with spaces or with tab characters, for what the Tab key types.

#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace vermilion {

enum class IndentStyle { Spaces, Tabs };

// The word of settings.ini for a style ("spaces", "tabs"), and back; any other text is Spaces.
const char* indent_style_id(IndentStyle style);
IndentStyle parse_indent_style(const std::string& id);

// How many bytes from the start of a text tell how it is indented.
inline constexpr std::size_t kIndentLookBytes = 256 * 1024;

// What the lines of `text` begin with, over its first kIndentLookBytes: a line that begins with a
// tab counts for Tabs, one that begins with two spaces or more for Spaces (one space alone is the
// middle of a comment's box), and an empty line, or one of blanks alone, for neither. The larger
// number wins; nothing when they are the same, as in a text without an indented line.
std::optional<IndentStyle> indent_style_of(std::string_view text);

// What the Tab key types in a document: always a tab in a makefile (`language` is GtkSourceView's
// id), which has no other way to begin a recipe's line; else what the document is indented with
// (`found`); else what Settings say (`chosen`).
IndentStyle indent_style_for(const std::string& language, std::optional<IndentStyle> found,
                             IndentStyle chosen);

} // namespace vermilion
