// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The size the main window opens at: the size of Settings, made to fit the screens.

#pragma once

#include <vector>

namespace vermilion {

// A width and a height in pixels.
struct WindowSize {
    int width = 0;
    int height = 0;
};

inline bool operator==(const WindowSize& a, const WindowSize& b) {
    return a.width == b.width && a.height == b.height;
}

inline bool operator!=(const WindowSize& a, const WindowSize& b) {
    return !(a == b);
}

// The size to open the main window at: `wanted`, each side made no larger than the same side of
// the largest screen in `screens`. The largest screen is the one with the greatest area (width
// times height, counted without overflow); of screens with the same area, the first. A screen
// whose width or height is 0 or less is ignored. With no screen left, `wanted` is returned as it
// is. The two sides are cut separately and never made larger.
WindowSize fit_window_size(WindowSize wanted, const std::vector<WindowSize>& screens);

} // namespace vermilion
