// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lines of a text whose line endings are LF: where each begins, and stretches of them.

#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace vermilion {

// The place in `text` where each of its lines begins, and the end of the text after the last one,
// so there is always one more than lines. A line goes up to and including its LF; the last may have
// none.
std::vector<std::size_t> line_starts(std::string_view text);

// Lines `begin` to `end` (not included) of `text`, whose line_starts() are `starts`.
std::string_view lines_of(std::string_view text, const std::vector<std::size_t>& starts,
                          std::size_t begin, std::size_t end);

} // namespace vermilion
