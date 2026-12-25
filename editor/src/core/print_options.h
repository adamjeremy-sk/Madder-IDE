// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What a printed page shows, and its measures.

#pragma once

#include <string>

namespace vermilion {

// The ticks of the print dialog; print.ini keeps them.
struct PrintOptions {
    bool colours = true;       // the colours of the language
    bool line_numbers = false; // the document's own numbers beside the text
    bool header = true;        // the document's name and "Page 1 of 2" above the text
};

inline bool operator==(const PrintOptions& a, const PrintOptions& b) {
    return a.colours == b.colours && a.line_numbers == b.line_numbers && a.header == b.header;
}

inline bool operator!=(const PrintOptions& a, const PrintOptions& b) {
    return !(a == b);
}

// A sheet of paper and the edges that stay white, in points (1/72 inch).
struct PrintPaper {
    double width = 0.0;
    double height = 0.0;
    double top = 0.0;
    double bottom = 0.0;
    double left = 0.0;
    double right = 0.0;
};

inline constexpr double kPointsPerMillimetre = 72.0 / 25.4;

// The white edge on every side: 20 mm, which leaves room for the holes of a binder.
inline constexpr double kPrintMargin = 20.0 * kPointsPerMillimetre;

// The least room for text on a page, whatever the margins: 25 mm each way.
inline constexpr double kLeastPrintArea = 25.0 * kPointsPerMillimetre;

// The paper of `width` and `height` with kPrintMargin, or with the printer's own edge where that is
// wider, on every side. On a sheet too small for that (a label) the edges shrink alike, so that
// kLeastPrintArea, or all of a sheet still smaller, is left. `scale` is the person's enlargement
// (1.0: none), which the printing makes afterwards: the sheet and its edges are divided by it, so
// that the text fills the same area at any scale.
PrintPaper print_paper(double width, double height, const PrintPaper& hard_edges, double scale);

} // namespace vermilion
