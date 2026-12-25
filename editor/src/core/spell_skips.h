// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The parts of a text that the spelling word rules pass over: escapes, conversions, braces,
// paths, addresses and www names.

#pragma once

#include <cstddef>
#include <string_view>

namespace vermilion::spell {

// Each function looks at `text` from byte `at` up to `end`, the end of the piece (the next blank),
// and returns where the scan goes on.

// At a backslash: past it and the character after it; after \x, \u or \U also past the
// hexadecimal digits that follow.
std::size_t skip_escape(std::string_view text, std::size_t at, std::size_t end);

// At a %: past a printf conversion, %% or % [n$] [flags] [width] [.precision] [length]
// conversion; when no conversion character ends it, past the % alone.
std::size_t skip_conversion(std::string_view text, std::size_t at, std::size_t end);

// At { or $: past {...} or ${...} when it closes before the piece ends (braces inside are
// counted); otherwise past the first character alone.
std::size_t skip_braces(std::string_view text, std::size_t at, std::size_t end);

// Whether the piece [at, end) holds a / (a path, or a URL with a scheme).
bool is_path(std::string_view text, std::size_t at, std::size_t end);

// Whether the piece [at, end) holds an @ with a letter or digit on each side (an e-mail address).
bool is_address(std::string_view text, std::size_t at, std::size_t end);

// Whether "www." (any case) starts at `at`, before `end`.
bool starts_www(std::string_view text, std::size_t at, std::size_t end);

} // namespace vermilion::spell
