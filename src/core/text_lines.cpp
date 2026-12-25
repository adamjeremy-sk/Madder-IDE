// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Finds the lines of a text.

#include "core/text_lines.h"

namespace vermilion {

std::vector<std::size_t> line_starts(std::string_view text) {
    std::vector<std::size_t> starts{0};
    for (std::size_t at = text.find('\n'); at != std::string_view::npos;
         at = text.find('\n', at + 1)) {
        starts.push_back(at + 1);
    }
    if (starts.back() != text.size()) {
        starts.push_back(text.size());
    }
    return starts;
}

std::string_view lines_of(std::string_view text, const std::vector<std::size_t>& starts,
                          std::size_t begin, std::size_t end) {
    return text.substr(starts[begin], starts[end] - starts[begin]);
}

} // namespace vermilion
