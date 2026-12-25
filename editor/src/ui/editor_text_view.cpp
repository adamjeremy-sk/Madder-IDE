// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The editor text view: a final GtkSourceView subclass that dots the misspelt words in view.

#include "ui/editor_text_view.h"

G_DECLARE_FINAL_TYPE(VermilionEditorTextView, vermilion_editor_text_view, VERMILION,
                     EDITOR_TEXT_VIEW, GtkSourceView)

struct _VermilionEditorTextView {
    GtkSourceView parent_instance;
    GtkTextTag* underline; // borrowed from the buffer's tag table; null underlines nothing
    GdkRGBA colour;
};

G_DEFINE_FINAL_TYPE(VermilionEditorTextView, vermilion_editor_text_view, GTK_SOURCE_TYPE_VIEW)

namespace {

// One row of dots from x to x + width at the bottom of a line whose top is y and height `height`
// (buffer coordinates): one dot, repeated along the row.
void dot_row(GtkSnapshot* snapshot, const GdkRGBA& colour, int x, int width, int y, int height) {
    if (width <= 0) {
        return;
    }
    const float top = static_cast<float>(y + height - vermilion::ui::kMisspeltDot);
    const float dot = static_cast<float>(vermilion::ui::kMisspeltDot);
    graphene_rect_t bounds;
    graphene_rect_init(&bounds, static_cast<float>(x), top, static_cast<float>(width), dot);
    graphene_rect_t tile;
    graphene_rect_init(&tile, static_cast<float>(x), top,
                       static_cast<float>(vermilion::ui::kMisspeltPeriod), dot);
    gtk_snapshot_push_repeat(snapshot, &bounds, &tile);
    graphene_rect_t square;
    graphene_rect_init(&square, static_cast<float>(x), top, dot, dot);
    gtk_snapshot_append_color(snapshot, &colour, &square);
    gtk_snapshot_pop(snapshot);
}

// Dots [start, end) one display line at a time: the characters are walked, and a row ends where
// the next character starts on another line (word wrap).
void dot_range(GtkTextView* view, GtkSnapshot* snapshot, const GdkRGBA& colour,
               const GtkTextIter& start, const GtkTextIter& end) {
    GtkTextIter at = start;
    GdkRectangle first;
    gtk_text_view_get_iter_location(view, &at, &first);
    int left = first.x;
    int right = first.x + first.width;
    int top = first.y;
    int height = first.height;
    while (gtk_text_iter_forward_char(&at) && gtk_text_iter_compare(&at, &end) < 0) {
        GdkRectangle place;
        gtk_text_view_get_iter_location(view, &at, &place);
        if (place.y != top) {
            dot_row(snapshot, colour, left, right - left, top, height);
            left = place.x;
            top = place.y;
            height = place.height;
        }
        right = place.x + place.width;
    }
    dot_row(snapshot, colour, left, right - left, top, height);
}

// Every range of `tag` that is in view, cut to the lines in view.
void dot_tag(GtkTextView* view, GtkTextTag* tag, const GdkRGBA& colour, GtkSnapshot* snapshot) {
    GdkRectangle visible;
    gtk_text_view_get_visible_rect(view, &visible);
    GtkTextIter at;
    GtkTextIter last;
    gtk_text_view_get_line_at_y(view, &at, visible.y, nullptr);
    gtk_text_view_get_line_at_y(view, &last, visible.y + visible.height, nullptr);
    if (!gtk_text_iter_ends_line(&last)) {
        gtk_text_iter_forward_to_line_end(&last);
    }
    if (!gtk_text_iter_has_tag(&at, tag) && !gtk_text_iter_forward_to_tag_toggle(&at, tag)) {
        return;
    }
    while (gtk_text_iter_compare(&at, &last) < 0) {
        GtkTextIter stop = at;
        gtk_text_iter_forward_to_tag_toggle(&stop, tag);
        if (gtk_text_iter_compare(&stop, &last) > 0) {
            stop = last;
        }
        if (gtk_text_iter_compare(&at, &stop) < 0) {
            dot_range(view, snapshot, colour, at, stop);
        }
        at = stop;
        if (!gtk_text_iter_forward_to_tag_toggle(&at, tag)) {
            break;
        }
    }
}

void snapshot_layer(GtkTextView* view, GtkTextViewLayer layer, GtkSnapshot* snapshot) {
    GTK_TEXT_VIEW_CLASS(vermilion_editor_text_view_parent_class)
        ->snapshot_layer(view, layer, snapshot);
    VermilionEditorTextView* self = VERMILION_EDITOR_TEXT_VIEW(view);
    if (layer == GTK_TEXT_VIEW_LAYER_ABOVE_TEXT && self->underline != nullptr) {
        dot_tag(view, self->underline, self->colour, snapshot);
    }
}

} // namespace

static void vermilion_editor_text_view_class_init(VermilionEditorTextViewClass* klass) {
    GTK_TEXT_VIEW_CLASS(klass)->snapshot_layer = snapshot_layer;
}

static void vermilion_editor_text_view_init(VermilionEditorTextView* self) {
    self->underline = nullptr;
    gdk_rgba_parse(&self->colour, vermilion::ui::kMisspeltLight);
}

namespace vermilion::ui {

GtkWidget* editor_text_view_new(GtkSourceBuffer* buffer) {
    return GTK_WIDGET(
        g_object_new(vermilion_editor_text_view_get_type(), "buffer", buffer, nullptr));
}

void editor_text_view_set_underline(GtkWidget* view, GtkTextTag* tag) {
    g_return_if_fail(is_editor_text_view(view));
    VERMILION_EDITOR_TEXT_VIEW(view)->underline = tag;
    gtk_widget_queue_draw(view);
}

void editor_text_view_set_underline_colour(GtkWidget* view, const GdkRGBA& colour) {
    g_return_if_fail(is_editor_text_view(view));
    VERMILION_EDITOR_TEXT_VIEW(view)->colour = colour;
    gtk_widget_queue_draw(view);
}

GdkRGBA editor_text_view_underline_colour(GtkWidget* view) {
    g_return_val_if_fail(is_editor_text_view(view), GdkRGBA{});
    return VERMILION_EDITOR_TEXT_VIEW(view)->colour;
}

bool is_editor_text_view(GtkWidget* widget) {
    return widget != nullptr && VERMILION_IS_EDITOR_TEXT_VIEW(widget);
}

} // namespace vermilion::ui
