// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// batch_place(): looks for the neighbours of a late file among the tabs.

#include "core/batch_place.h"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace vermilion {

std::size_t batch_place(const std::vector<std::string>& tabs, const std::vector<std::string>& batch,
                        const std::string& path) {
    const auto self = std::find(batch.begin(), batch.end(), path);
    const auto place_of = [&tabs](const std::string& neighbour) {
        return static_cast<std::size_t>(std::find(tabs.begin(), tabs.end(), neighbour) -
                                        tabs.begin());
    };
    for (auto before = self; before != batch.begin();) {
        --before;
        const std::size_t place = place_of(*before);
        if (place < tabs.size()) {
            return place + 1;
        }
    }
    for (auto after = self; after != batch.end(); ++after) {
        const std::size_t place = place_of(*after);
        if (place < tabs.size()) {
            return place;
        }
    }
    return tabs.size();
}

} // namespace vermilion
