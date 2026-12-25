// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The pages of a printed document: where each begins, and how one is drawn. The printer, a PDF file
// and the preview all draw their pages here.

#pragma once

#include <cairo.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/print_options.h"
#include "core/print_pages.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/print_text.h"

namespace vermilion::ui {

// The size of the text on paper, in points: 92 columns of a usual monospace font fit between the
// margins of a Letter sheet.
inline constexpr double kPrintTextSize = 9.0;

// How the document looks on paper.
struct PrintLook {
    PrintOptions options;
    std::string name;  // the header's
    std::string font;  // a Pango font description, whose size is not used; empty: Monospace
    int tab_width = 4; // columns
};

// A Pango context for pages whose unit is the point: full reference.
gtkx::ObjectPtr<PangoContext> print_context();

// Lays a part of the text out, piece by piece (core/print_pages.h), and notes where each page
// begins; a page is laid out again when it is drawn. Long lines are wrapped, between words where
// they can be. A page break in the text begins a page. The text (borrowed) must outlive this
// object. Main loop only.
class PrintLayout {
public:
    PrintLayout(PrintText& text, const PrintPart& part, PrintLook look, const PrintPaper& paper,
                gtkx::ObjectPtr<PangoContext> context);

    PrintLayout(const PrintLayout&) = delete;
    PrintLayout& operator=(const PrintLayout&) = delete;

    // Works for about kPrintSliceUs and returns whether every page is known now. Call it until
    // then; pages() and draw() are for after that.
    bool step();
    bool done() const { return line_.index >= part_.lines(); }

    // How much of the text is laid out: 0.0 to 1.0.
    double progress() const;

    std::size_t pages() const { return flow_.pages().size(); }

    // Draws page `index` (from 0) on a sheet whose top left corner is the origin of `cr`, in
    // points. Does nothing for a page that there is not.
    void draw(cairo_t* cr, std::size_t index);

private:
    // A line of the text, cut into its pieces.
    struct Line {
        std::size_t index = 0;
        std::string text;
        std::vector<PrintPiece> pieces;
        bool break_after = false;
    };
    // What to do with a row of layout_, whose height is given: false ends the walk.
    using RowTaker = std::function<bool(const RowPlace&, PangoLayoutIter*, double)>;

    Line line_at(std::size_t index) const;
    void open_line(std::size_t index);
    void add_piece();
    void set_piece(const Line& line, std::size_t piece);
    bool rows(const RowPlace& first, const RowTaker& each);
    void draw_header(cairo_t* cr, std::size_t index);
    void draw_row(cairo_t* cr, const RowPlace& place, PangoLayoutIter* iter, double y);
    void draw_number(cairo_t* cr, std::size_t line, double baseline);
    double text_left() const { return paper_.left + number_width_; }

    PrintText& text_; // borrowed
    PrintPart part_;
    PrintLook look_;
    PrintPaper paper_;
    gtkx::ObjectPtr<PangoContext> context_;
    gtkx::ObjectPtr<PangoLayout> layout_;  // of the text
    gtkx::ObjectPtr<PangoLayout> numbers_; // of the line numbers
    gtkx::ObjectPtr<PangoLayout> small_;   // of the header
    double number_width_ = 0.0;            // of the column of line numbers with its gap
    double header_height_ = 0.0;
    PageFlow flow_{0.0};
    Line line_; // the one being laid out, and its next piece
    std::size_t next_piece_ = 0;
    std::size_t coloured_ = 0; // the lines before it have their colours
};

// How long one step() works, in microseconds.
inline constexpr gint64 kPrintSliceUs = 25000;

} // namespace vermilion::ui
