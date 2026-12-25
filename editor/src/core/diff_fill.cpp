// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The colours of a diff pane's rows as runs, and the slices of its text.

#include "core/diff_fill.h"

#include <algorithm>
#include <iterator>

namespace vermilion {

RowShade row_shade(const DiffRow& row, PaneSide side) {
    switch (row.kind) {
    case RowKind::Same:
        return RowShade::None;
    case RowKind::Changed:
        return RowShade::Changed;
    case RowKind::Removed:
        return side == PaneSide::Left ? RowShade::Removed : RowShade::Filler;
    case RowKind::Added:
        return side == PaneSide::Left ? RowShade::Filler : RowShade::Added;
    case RowKind::Marker:
        return RowShade::Marker;
    }
    return RowShade::None;
}

std::vector<ShadeRun> shade_runs(const DiffLayout& layout, PaneSide side) {
    std::vector<ShadeRun> runs;
    for (std::size_t r = 0; r < layout.rows.size(); ++r) {
        const RowShade shade = row_shade(layout.rows[r], side);
        if (shade == RowShade::None) {
            continue;
        }
        if (!runs.empty() && runs.back().shade == shade && runs.back().end == r) {
            runs.back().end = r + 1;
        } else {
            runs.push_back(ShadeRun{shade, r, r + 1});
        }
    }
    return runs;
}

RowShade shade_at(const std::vector<ShadeRun>& runs, std::size_t row) {
    // The first run that begins after `row`; the run before it is the only one that can hold it.
    const auto it =
        std::upper_bound(runs.begin(), runs.end(), row,
                         [](std::size_t value, const ShadeRun& run) { return value < run.begin; });
    if (it == runs.begin()) {
        return RowShade::None;
    }
    const ShadeRun& run = *std::prev(it);
    return row < run.end ? run.shade : RowShade::None;
}

std::size_t next_slice_end(std::string_view text, std::size_t from, std::size_t target) {
    if (text.size() - from <= target) {
        return text.size();
    }
    const std::size_t last = text.substr(from, target).rfind('\n');
    if (last != std::string_view::npos) {
        return from + last + 1;
    }
    const std::size_t next = text.find('\n', from + target);
    return next == std::string_view::npos ? text.size() : next + 1;
}

} // namespace vermilion
