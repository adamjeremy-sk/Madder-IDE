// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The size the main window opens at: the size of Settings, made to fit the screens.

#include "core/window_size.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace vermilion {

WindowSize fit_window_size(WindowSize wanted, const std::vector<WindowSize>& screens) {
    bool have = false;
    WindowSize largest{};
    std::int64_t best = -1;
    for (const WindowSize& screen : screens) {
        if (screen.width <= 0 || screen.height <= 0) {
            continue;
        }
        const std::int64_t area =
            static_cast<std::int64_t>(screen.width) * static_cast<std::int64_t>(screen.height);
        if (!have || area > best) {
            have = true;
            best = area;
            largest = screen;
        }
    }
    if (!have) {
        return wanted;
    }
    return WindowSize{std::min(wanted.width, largest.width),
                      std::min(wanted.height, largest.height)};
}

} // namespace vermilion
