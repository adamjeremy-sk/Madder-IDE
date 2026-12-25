// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The steps of a zoom.

#include "core/zoom.h"

namespace vermilion {

namespace {

constexpr int kSteps[] = {kZoomLeast, 60,  70,  80,  90,  kZoomNormal, 110,
                          125,        150, 175, 200, 250, kZoomMost};

} // namespace

int zoom_in(int percent) {
    for (const int step : kSteps) {
        if (step > percent) {
            return step;
        }
    }
    return kZoomMost;
}

int zoom_out(int percent) {
    int before = kZoomLeast;
    for (const int step : kSteps) {
        if (step >= percent) {
            break;
        }
        before = step;
    }
    return before;
}

} // namespace vermilion
