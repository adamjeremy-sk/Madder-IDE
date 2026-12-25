// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Fills the gutter of a diff pane.

#include "ui/diff_gutter.h"

#include <algorithm>
#include <string>
#include <utility>

#include "ui/diff_choice_renderer.h"
#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

namespace {

// The gap at both sides of the numbers, in pixels.
constexpr int kNumberPad = 5;

constexpr const char* kIcons[3] = {"go-next-symbolic", "list-add-symbolic",
                                   "object-select-symbolic"};

// The size of `text` in the font of `view`.
void size_of(GtkSourceView* view, const std::string& text, int* width, int* height) {
    auto layout = gtkx::ObjectPtr<PangoLayout>::adopt(
        gtk_widget_create_pango_layout(GTK_WIDGET(view), text.c_str()));
    pango_layout_get_pixel_size(layout.get(), width, height);
}

std::string widest_number(std::size_t highest) {
    return std::string(std::max<std::size_t>(std::to_string(highest).size(), 2), '0');
}

} // namespace

// The renderers are floating; the gutter sinks them.
DiffGutter::DiffGutter(GtkSourceView* view) : view_(view) {
    GtkSourceGutter* gutter = gtk_source_view_get_gutter(view, GTK_TEXT_WINDOW_LEFT); // borrowed
    for (std::size_t i = 0; i < columns_.size(); ++i) {
        columns_[i] = diff_choice_renderer_new(kIcons[i]);
        gtk_widget_set_visible(columns_[i], FALSE);
        gtk_source_gutter_insert(gutter, GTK_SOURCE_GUTTER_RENDERER(columns_[i]),
                                 static_cast<int>(i));
        clicked_[i] = gtkx::connect<void(GtkSourceGutterRenderer*, GtkTextIter*, GdkRectangle*,
                                         guint, GdkModifierType, gint)>(
            columns_[i], "activate",
            [this, i](GtkSourceGutterRenderer*, GtkTextIter* at, GdkRectangle*, guint, // borrowed
                      GdkModifierType, gint) {
                const std::function<void(std::size_t, DiffChoice)> run = chosen_;
                if (run) {
                    run(static_cast<std::size_t>(gtk_text_iter_get_line(at)),
                        static_cast<DiffChoice>(i));
                }
            });
    }
    numbers_view_ = GTK_WIDGET(gtk_source_gutter_renderer_text_new());
    gtk_source_gutter_renderer_set_xalign(GTK_SOURCE_GUTTER_RENDERER(numbers_view_), 1.0f);
    gtk_source_gutter_renderer_set_xpad(GTK_SOURCE_GUTTER_RENDERER(numbers_view_), kNumberPad);
    gtk_widget_add_css_class(numbers_view_, "line-numbers");
    gtk_source_gutter_insert(gutter, GTK_SOURCE_GUTTER_RENDERER(numbers_view_), 10);
    query_ = gtkx::connect<void(GtkSourceGutterRenderer*, GObject*, guint)>(
        numbers_view_, "query-data",
        [this](GtkSourceGutterRenderer* renderer, GObject* lines, guint row) {
            // The hidden rows of a fold are asked for too, all at one place and with no height.
            const bool hidden = gutter_row(GTK_SOURCE_GUTTER_LINES(lines), row).height <= 0;
            const std::uint32_t number = hidden ? 0 : number_at(row);
            const std::string text = number == 0 ? std::string() : std::to_string(number);
            gtk_source_gutter_renderer_text_set_text(GTK_SOURCE_GUTTER_RENDERER_TEXT(renderer),
                                                     text.c_str(), static_cast<int>(text.size()));
        });
}

std::vector<std::uint32_t> DiffGutter::numbers_of(const DiffLayout& layout, PaneSide side) {
    std::vector<std::uint32_t> numbers;
    numbers.reserve(layout.rows.size());
    for (const DiffRow& row : layout.rows) {
        const std::size_t line = side == PaneSide::Left ? row.left : row.right;
        numbers.push_back(line == kDiffNoLine ? 0 : static_cast<std::uint32_t>(line + 1));
    }
    return numbers;
}

void DiffGutter::set_numbers(std::vector<std::uint32_t> numbers) {
    numbers_ = std::move(numbers);
    highest_ = numbers_.empty() ? 0 : *std::max_element(numbers_.begin(), numbers_.end());
    measure();
    gtk_widget_queue_draw(numbers_view_);
}

void DiffGutter::show_choices(const std::array<bool, 3>& columns, const ChoiceRows& rows, bool on) {
    for (std::size_t i = 0; i < columns_.size(); ++i) {
        gtk_widget_set_visible(columns_[i], columns[i] ? TRUE : FALSE);
        diff_choice_renderer_set_rows(columns_[i], rows[i], on);
    }
}

void DiffGutter::set_listener(std::function<void(std::size_t, DiffChoice)> chosen) {
    chosen_ = std::move(chosen);
}

void DiffGutter::measure() {
    int width = 0;
    int height = 0;
    size_of(view_, widest_number(highest_), &width, &height);
    gtk_widget_set_size_request(numbers_view_, width + 2 * kNumberPad, -1);
    for (GtkWidget* column : columns_) {
        gtk_widget_set_size_request(column, height + 6, -1);
    }
}

int DiffGutter::width_for(std::size_t lines, int columns) const {
    int width = 0;
    int height = 0;
    size_of(view_, widest_number(lines), &width, &height);
    return width + 2 * kNumberPad + columns * (height + 6);
}

} // namespace vermilion::ui
