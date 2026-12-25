// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The diff text view: a final GtkSourceView subclass that paints the rows' colours below the text.

#include "ui/diff_text_view.h"

#include <gtksourceview/gtksource.h>

#include <cstddef>

G_DECLARE_FINAL_TYPE(VermilionDiffTextView, vermilion_diff_text_view, VERMILION, DIFF_TEXT_VIEW,
                     GtkSourceView)

struct _VermilionDiffTextView {
    GtkSourceView parent_instance;
    const vermilion::ui::DiffPaint* paint; // borrowed; null paints nothing
};

G_DEFINE_FINAL_TYPE(VermilionDiffTextView, vermilion_diff_text_view, GTK_SOURCE_TYPE_VIEW)

namespace {

// Walks down by y so that hidden rows (no height) are passed over.
void paint_rows(GtkTextView* view, const vermilion::ui::DiffPaint& paint, GtkSnapshot* snapshot) {
    GdkRectangle visible;
    gtk_text_view_get_visible_rect(view, &visible);
    const int bottom = visible.y + visible.height;
    int y = visible.y;
    while (y < bottom) {
        GtkTextIter line;
        int line_top = 0;
        gtk_text_view_get_line_at_y(view, &line, y, &line_top);
        int top = 0;
        int height = 0;
        gtk_text_view_get_line_yrange(view, &line, &top, &height);
        if (top + height <= y) {
            break;
        }
        const std::size_t row = static_cast<std::size_t>(gtk_text_iter_get_line(&line));
        const vermilion::RowShade shade = vermilion::shade_at(paint.runs, row);
        if (shade != vermilion::RowShade::None) {
            const std::size_t index = static_cast<std::size_t>(shade);
            const GdkRGBA* colour = (row >= paint.band_begin && row < paint.band_end)
                                        ? &paint.band[index]
                                        : &paint.colours[index];
            graphene_rect_t area;
            graphene_rect_init(&area, static_cast<float>(visible.x), static_cast<float>(top),
                               static_cast<float>(visible.width), static_cast<float>(height));
            gtk_snapshot_append_color(snapshot, colour, &area);
        }
        y = top + height;
    }
}

void snapshot_layer(GtkTextView* view, GtkTextViewLayer layer, GtkSnapshot* snapshot) {
    const vermilion::ui::DiffPaint* paint = VERMILION_DIFF_TEXT_VIEW(view)->paint;
    if (layer == GTK_TEXT_VIEW_LAYER_BELOW_TEXT && paint != nullptr) {
        paint_rows(view, *paint, snapshot);
    }
    GTK_TEXT_VIEW_CLASS(vermilion_diff_text_view_parent_class)
        ->snapshot_layer(view, layer, snapshot);
}

} // namespace

static void vermilion_diff_text_view_class_init(VermilionDiffTextViewClass* klass) {
    GTK_TEXT_VIEW_CLASS(klass)->snapshot_layer = snapshot_layer;
}

static void vermilion_diff_text_view_init(VermilionDiffTextView* self) {
    self->paint = nullptr;
}

namespace vermilion::ui {

GtkWidget* diff_text_view_new() {
    return GTK_WIDGET(g_object_new(vermilion_diff_text_view_get_type(), nullptr));
}

void diff_text_view_set_paint(GtkWidget* view, const DiffPaint* paint) {
    g_return_if_fail(is_diff_text_view(view));
    VERMILION_DIFF_TEXT_VIEW(view)->paint = paint;
    gtk_widget_queue_draw(view);
}

const DiffPaint* diff_text_view_paint(GtkWidget* view) {
    g_return_val_if_fail(is_diff_text_view(view), nullptr);
    return VERMILION_DIFF_TEXT_VIEW(view)->paint;
}

bool is_diff_text_view(GtkWidget* widget) {
    return widget != nullptr && VERMILION_IS_DIFF_TEXT_VIEW(widget);
}

} // namespace vermilion::ui
