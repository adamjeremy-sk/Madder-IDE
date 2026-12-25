// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The white edges of a sheet of paper.

#include "core/print_options.h"

#include <algorithm>

namespace vermilion {

namespace {

// Makes the two edges of one direction leave `least` of `size` free.
void fit(double size, double* first, double* second) {
    const double least = std::min(kLeastPrintArea, size);
    const double most = size - least;
    const double both = *first + *second;
    if (both > most) {
        *first *= most / both;
        *second *= most / both;
    }
}

} // namespace

PrintPaper print_paper(double width, double height, const PrintPaper& hard_edges, double scale) {
    PrintPaper paper;
    paper.top = std::max(kPrintMargin, hard_edges.top);
    paper.bottom = std::max(kPrintMargin, hard_edges.bottom);
    paper.left = std::max(kPrintMargin, hard_edges.left);
    paper.right = std::max(kPrintMargin, hard_edges.right);
    fit(width, &paper.left, &paper.right);
    fit(height, &paper.top, &paper.bottom);
    const double factor = scale > 0.0 ? scale : 1.0;
    paper.width = width / factor;
    paper.height = height / factor;
    paper.top /= factor;
    paper.bottom /= factor;
    paper.left /= factor;
    paper.right /= factor;
    return paper;
}

} // namespace vermilion
