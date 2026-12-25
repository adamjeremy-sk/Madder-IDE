// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The steps of a zoom, in percent.

#pragma once

namespace vermilion {

inline constexpr int kZoomNormal = 100;
inline constexpr int kZoomLeast = 50;
inline constexpr int kZoomMost = 300;

// The next larger and the next smaller step after `percent`, which need not be a step itself; the
// last step stays. The steps: 50 60 70 80 90 100 110 125 150 175 200 250 300.
int zoom_in(int percent);
int zoom_out(int percent);

} // namespace vermilion
