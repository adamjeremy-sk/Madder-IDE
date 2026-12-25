// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Lays a document out in pages and draws them, with Pango and cairo.

#include "ui/print_layout.h"

#include <pango/pangocairo.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/print_pages.h"
#include "core/translate.h"
#include "ui/print_text.h"

namespace vermilion::ui {

namespace {

constexpr double kSmallSize = 8.0;  // the header's text, in points
constexpr double kHeaderGap = 10.0; // from the header's rule to the text
constexpr double kRuleGap = 3.0;    // from the header's text to its rule
constexpr double kNumberGap = 10.0; // from the numbers to the text
constexpr double kGrey = 0.45;      // of the numbers and the header
constexpr std::size_t kColourLines = 500;

using FontPtr = std::unique_ptr<PangoFontDescription, decltype(&pango_font_description_free)>;
using IterPtr = std::unique_ptr<PangoLayoutIter, decltype(&pango_layout_iter_free)>;

double points(int pango_units) {
    return static_cast<double>(pango_units) / PANGO_SCALE;
}

int pango_units(double value) {
    return static_cast<int>(value * PANGO_SCALE);
}

double layout_width(PangoLayout* layout) {
    int width = 0;
    pango_layout_get_size(layout, &width, nullptr);
    return points(width);
}

double layout_height(PangoLayout* layout) {
    int height = 0;
    pango_layout_get_size(layout, nullptr, &height);
    return points(height);
}

// `name` at `size` points; Monospace when it names no family.
FontPtr font_at(const std::string& name, double size) {
    FontPtr font(pango_font_description_from_string(name.c_str()), &pango_font_description_free);
    if (pango_font_description_get_family(font.get()) == nullptr) {
        pango_font_description_set_family(font.get(), "Monospace");
    }
    pango_font_description_set_size(font.get(), pango_units(size));
    return font;
}

// Every `columns` columns of the layout's font a tab stop.
void set_tabs(PangoLayout* layout, int columns) {
    pango_layout_set_text(layout, std::string(static_cast<std::size_t>(columns), ' ').c_str(), -1);
    int width = 0;
    pango_layout_get_size(layout, &width, nullptr);
    PangoTabArray* tabs = pango_tab_array_new(1, FALSE);
    pango_tab_array_set_tab(tabs, 0, PANGO_TAB_LEFT, std::max(width, 1));
    pango_layout_set_tabs(layout, tabs); // copies
    pango_tab_array_free(tabs);
}

double small_height(PangoLayout* small) {
    pango_layout_set_text(small, "Xg", -1);
    return layout_height(small);
}

} // namespace

gtkx::ObjectPtr<PangoContext> print_context() {
    auto context = gtkx::ObjectPtr<PangoContext>::adopt(
        pango_font_map_create_context(pango_cairo_font_map_get_default()));
    cairo_font_options_t* options = cairo_font_options_create();
    // The screen's own setting may colour the edges of the letters for its pixels (as on Ubuntu
    // 26.10); paper has none, and the preview shows the paper.
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_NONE);
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
    pango_cairo_context_set_font_options(context.get(), options); // copies
    cairo_font_options_destroy(options);
    pango_cairo_context_set_resolution(context.get(), 72.0); // a unit is a point
    // The advances as they are: rounded to whole points, the letters would stand unevenly.
    pango_context_set_round_glyph_positions(context.get(), FALSE);
    return context;
}

PrintLayout::PrintLayout(PrintText& text, const PrintPart& part, PrintLook look,
                         const PrintPaper& paper, gtkx::ObjectPtr<PangoContext> context)
    : text_(text), part_(part), look_(std::move(look)), paper_(paper), context_(std::move(context)),
      layout_(gtkx::ObjectPtr<PangoLayout>::adopt(pango_layout_new(context_.get()))),
      numbers_(gtkx::ObjectPtr<PangoLayout>::adopt(pango_layout_new(context_.get()))),
      small_(gtkx::ObjectPtr<PangoLayout>::adopt(pango_layout_new(context_.get()))) {
    const FontPtr font = font_at(look_.font, kPrintTextSize);
    pango_layout_set_font_description(layout_.get(), font.get());
    pango_layout_set_font_description(numbers_.get(), font.get());
    pango_layout_set_font_description(small_.get(), font_at("Sans", kSmallSize).get());
    if (look_.options.header) {
        header_height_ = small_height(small_.get()) + kRuleGap + kHeaderGap;
    }
    if (look_.options.line_numbers) {
        const std::string widest(std::to_string(part_.last_line + 1).size(), '0');
        pango_layout_set_text(numbers_.get(), widest.c_str(), -1);
        number_width_ = layout_width(numbers_.get()) + kNumberGap;
    }
    set_tabs(layout_.get(), std::max(look_.tab_width, 1));
    const double width = paper_.width - paper_.right - text_left();
    pango_layout_set_width(layout_.get(), std::max(pango_units(width), 1));
    pango_layout_set_wrap(layout_.get(), PANGO_WRAP_WORD_CHAR);
    flow_ = PageFlow(paper_.height - paper_.top - paper_.bottom - header_height_);
    open_line(0);
}

PrintLayout::Line PrintLayout::line_at(std::size_t index) const {
    Line line;
    line.index = index;
    if (index < part_.lines()) {
        line.text = text_.line(part_, index);
        line.pieces = print_pieces(line.text, &line.break_after);
    }
    return line;
}

void PrintLayout::open_line(std::size_t index) {
    if (look_.options.colours && index >= coloured_ && index < part_.lines()) {
        text_.colour_lines(part_, index, kColourLines);
        coloured_ = index + kColourLines;
    }
    line_ = line_at(index);
    next_piece_ = 0;
}

void PrintLayout::set_piece(const Line& line, std::size_t piece) {
    const PrintPiece& bytes = line.pieces[piece];
    pango_layout_set_text(layout_.get(), line.text.c_str() + bytes.begin,
                          static_cast<int>(bytes.end - bytes.begin));
    if (look_.options.colours) {
        const AttrListPtr list = text_.attributes(part_, line.index, bytes.begin, bytes.end);
        pango_layout_set_attributes(layout_.get(), list.get()); // takes a reference
    }
}

// Gives the rows of layout_, a piece's, from `first` on to `each`; whether it took them all.
bool PrintLayout::rows(const RowPlace& first, const RowTaker& each) {
    const IterPtr iter(pango_layout_get_iter(layout_.get()), &pango_layout_iter_free);
    std::size_t row = 0;
    do {
        if (row >= first.row) {
            int top = 0;
            int bottom = 0;
            pango_layout_iter_get_line_yrange(iter.get(), &top, &bottom);
            const RowPlace place{first.line, first.piece, row};
            if (!each(place, iter.get(), points(bottom - top))) {
                return false;
            }
        }
        ++row;
    } while (pango_layout_iter_next_line(iter.get()) != FALSE);
    return true;
}

// The next piece of line_, or the end of that line.
void PrintLayout::add_piece() {
    if (next_piece_ == line_.pieces.size()) {
        if (line_.break_after) {
            flow_.break_page();
        }
        open_line(line_.index + 1);
        return;
    }
    if (line_.pieces[next_piece_].new_page) {
        flow_.break_page();
    }
    set_piece(line_, next_piece_);
    rows(RowPlace{line_.index, next_piece_, 0},
         [this](const RowPlace& place, PangoLayoutIter*, double height) {
             flow_.add_row(place, height);
             return true;
         });
    ++next_piece_;
}

bool PrintLayout::step() {
    const gint64 end = g_get_monotonic_time() + kPrintSliceUs;
    while (!done()) {
        add_piece();
        if (g_get_monotonic_time() >= end) {
            break;
        }
    }
    return done();
}

double PrintLayout::progress() const {
    const double pieces = std::max(1.0, static_cast<double>(line_.pieces.size()));
    const double lines =
        static_cast<double>(line_.index) + static_cast<double>(next_piece_) / pieces;
    return std::min(1.0, lines / static_cast<double>(part_.lines()));
}

void PrintLayout::draw_header(cairo_t* cr, std::size_t index) {
    const std::string page =
        fill(tr("Page {number} of {total}"),
             {{"number", std::to_string(index + 1)}, {"total", std::to_string(pages())}});
    const double right = paper_.width - paper_.right;
    pango_layout_set_width(small_.get(), -1);
    pango_layout_set_text(small_.get(), page.c_str(), -1);
    const double page_width = layout_width(small_.get());
    const double height = layout_height(small_.get());
    cairo_set_source_rgb(cr, kGrey, kGrey, kGrey);
    cairo_move_to(cr, right - page_width, paper_.top);
    pango_cairo_show_layout(cr, small_.get());
    const double left_over = right - paper_.left - page_width - kNumberGap;
    pango_layout_set_text(small_.get(), look_.name.c_str(), -1);
    pango_layout_set_single_paragraph_mode(small_.get(), TRUE);
    pango_layout_set_ellipsize(small_.get(), PANGO_ELLIPSIZE_MIDDLE);
    pango_layout_set_width(small_.get(), std::max(pango_units(left_over), 1));
    cairo_move_to(cr, paper_.left, paper_.top);
    pango_cairo_show_layout(cr, small_.get());
    pango_layout_set_ellipsize(small_.get(), PANGO_ELLIPSIZE_NONE);
    const double rule = paper_.top + height + kRuleGap;
    cairo_set_line_width(cr, 0.5);
    cairo_move_to(cr, paper_.left, rule);
    cairo_line_to(cr, right, rule);
    cairo_stroke(cr);
}

// The number of a line, its right edge kNumberGap before the text.
void PrintLayout::draw_number(cairo_t* cr, std::size_t line, double baseline) {
    const std::string number =
        std::to_string(static_cast<std::size_t>(part_.first_line) + line + 1);
    pango_layout_set_text(numbers_.get(), number.c_str(), -1);
    cairo_set_source_rgb(cr, kGrey, kGrey, kGrey);
    cairo_move_to(cr, text_left() - kNumberGap - layout_width(numbers_.get()), baseline);
    pango_cairo_show_layout_line(cr, pango_layout_get_line_readonly(numbers_.get(), 0));
}

void PrintLayout::draw_row(cairo_t* cr, const RowPlace& place, PangoLayoutIter* iter, double y) {
    int top = 0;
    pango_layout_iter_get_line_yrange(iter, &top, nullptr);
    const double baseline = y + points(pango_layout_iter_get_baseline(iter) - top);
    PangoRectangle extents;
    pango_layout_iter_get_line_extents(iter, nullptr, &extents);
    if (look_.options.line_numbers && place.piece == 0 && place.row == 0) {
        draw_number(cr, place.line, baseline);
    }
    cairo_set_source_rgb(cr, 0.0, 0.0, 0.0);
    cairo_move_to(cr, text_left() + points(extents.x), baseline);
    pango_cairo_show_layout_line(cr, pango_layout_iter_get_line_readonly(iter));
}

void PrintLayout::draw(cairo_t* cr, std::size_t index) {
    if (index >= pages()) {
        return;
    }
    cairo_save(cr);
    if (look_.options.header) {
        draw_header(cr, index);
    }
    const bool last_page = index + 1 == pages();
    const RowPlace stop = last_page ? RowPlace{part_.lines(), 0, 0} : flow_.pages()[index + 1];
    double y = paper_.top + header_height_;
    const RowTaker each = [&](const RowPlace& place, PangoLayoutIter* iter, double height) {
        if (place == stop) {
            return false;
        }
        draw_row(cr, place, iter, y);
        y += height;
        return true;
    };
    RowPlace at = flow_.pages()[index];
    bool more = true;
    while (more && at.line < part_.lines()) {
        const Line line = line_at(at.line);
        while (more && at.piece < line.pieces.size()) {
            set_piece(line, at.piece);
            more = rows(at, each);
            at = RowPlace{at.line, at.piece + 1, 0};
        }
        at = RowPlace{at.line + 1, 0, 0};
    }
    cairo_restore(cr);
}

} // namespace vermilion::ui
