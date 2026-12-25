// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The pieces of a line for the printer, and the flow of rows into pages.

#include "core/print_pages.h"

#include <cstddef>
#include <string_view>
#include <vector>

namespace vermilion {

namespace {

// How far back from the end of a full piece a blank is looked for, to cut there.
constexpr std::size_t kLookBack = 256;

bool continues_character(char c) {
    return (static_cast<unsigned char>(c) & 0xC0U) == 0x80U;
}

// Where the piece that begins at `begin` ends, at `end` at the latest: after a blank near the most
// that a piece takes, or else between two characters.
std::size_t piece_end(std::string_view line, std::size_t begin, std::size_t end) {
    if (end - begin <= kMostInPiece) {
        return end;
    }
    const std::size_t most = begin + kMostInPiece;
    for (std::size_t at = most; at > most - kLookBack; --at) {
        if (line[at - 1] == ' ') {
            return at;
        }
    }
    std::size_t at = most;
    while (at > begin + 1 && continues_character(line[at])) {
        --at;
    }
    return at;
}

} // namespace

std::vector<PrintPiece> print_pieces(std::string_view line, bool* new_page) {
    *new_page = false;
    if (line.empty()) {
        return {PrintPiece{}};
    }
    std::vector<PrintPiece> pieces;
    std::size_t begin = 0;
    while (begin <= line.size()) {
        const std::size_t found = line.find(kPageBreak, begin);
        const std::size_t end = found == std::string_view::npos ? line.size() : found;
        while (begin < end) {
            const std::size_t cut = piece_end(line, begin, end);
            pieces.push_back(PrintPiece{begin, cut, *new_page});
            *new_page = false;
            begin = cut;
        }
        if (found == std::string_view::npos) {
            break;
        }
        *new_page = true;
        begin = found + 1;
    }
    return pieces;
}

void PageFlow::add_row(const RowPlace& place, double height) {
    if (empty_) {
        pages_.back() = place;
    } else if (broken_ || used_ + height > height_) {
        pages_.push_back(place);
        used_ = 0.0;
    }
    empty_ = false;
    broken_ = false;
    used_ += height;
}

void PageFlow::break_page() {
    broken_ = true; // add_row() has nothing to break on a page without a row
}

} // namespace vermilion
