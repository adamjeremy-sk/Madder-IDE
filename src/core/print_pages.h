// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Where a printed text breaks: the pieces of a line that a page break inside it makes, and the rows
// that begin each page.

#pragma once

#include <cstddef>
#include <string_view>
#include <vector>

namespace vermilion {

// The page break of a text file: the form feed, which line printers have always taken for one.
inline constexpr char kPageBreak = '\f';

// The most bytes of a line that are laid out at once: the work for one piece grows faster than its
// length. A longer line goes on in the next piece, on a row of its own.
inline constexpr std::size_t kMostInPiece = 2048;

// A part of a line, in bytes. With `new_page` a page break stands before it.
struct PrintPiece {
    std::size_t begin = 0;
    std::size_t end = 0;
    bool new_page = false;
};

inline bool operator==(const PrintPiece& a, const PrintPiece& b) {
    return a.begin == b.begin && a.end == b.end && a.new_page == b.new_page;
}

// The pieces of `line` (UTF-8, without its line end), in order. The page breaks themselves are in
// none of them. An empty part beside a page break is left out, so a page break on a line of its own
// leaves no empty row behind; when the last part of the line is left out, `*new_page` tells that
// the next line begins a page (it is false otherwise). A line without text and without a page break
// is one empty piece: an empty row.
std::vector<PrintPiece> print_pieces(std::string_view line, bool* new_page);

// The place of a row: its line, its piece of that line and its row of that piece, each from 0.
struct RowPlace {
    std::size_t line = 0;
    std::size_t piece = 0;
    std::size_t row = 0;
};

inline bool operator==(const RowPlace& a, const RowPlace& b) {
    return a.line == b.line && a.piece == b.piece && a.row == b.row;
}

// Fills pages with rows. There is always one page, which begins at the first line.
class PageFlow {
public:
    // `height` is the room for rows on a page, in the unit of the rows' heights.
    explicit PageFlow(double height) : height_(height) {}

    // The next row of the text. One that no longer fits begins the next page; one that is higher
    // than a page gets a page of its own.
    void add_row(const RowPlace& place, double height);

    // The next row begins a page. On a page without a row this does nothing, so page breaks one
    // after the other, or at the start or the end of a text, make no empty pages.
    void break_page();

    // The first row of each page.
    const std::vector<RowPlace>& pages() const { return pages_; }

private:
    double height_;
    double used_ = 0.0;
    bool empty_ = true;
    bool broken_ = false;
    std::vector<RowPlace> pages_{RowPlace{}};
};

} // namespace vermilion
