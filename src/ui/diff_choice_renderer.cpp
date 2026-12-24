// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Draws the buttons of the choices and says which rows can be clicked.

#include "ui/diff_choice_renderer.h"

#include <algorithm>
#include <cmath>
#include <utility>

G_DECLARE_FINAL_TYPE(VermilionDiffChoice, vermilion_diff_choice, VERMILION, DIFF_CHOICE,
                     GtkSourceGutterRenderer)

struct _VermilionDiffChoice {
    GtkSourceGutterRenderer parent_instance;
    char* icon_name;
    GtkIconPaintable* icon; // looked up for `icon_size` at the first drawing
    int icon_size;
    std::vector<std::size_t>* rows;
    bool on;
};

G_DEFINE_FINAL_TYPE(VermilionDiffChoice, vermilion_diff_choice, GTK_SOURCE_TYPE_GUTTER_RENDERER)

namespace {

// The gap round a button and the corners of it, in pixels.
constexpr float kGap = 1.0f;
constexpr float kCorner = 4.0f;
constexpr int kIconSize = 16;

bool has_row(const VermilionDiffChoice* self, std::size_t row) {
    return std::binary_search(self->rows->begin(), self->rows->end(), row);
}

GtkIconPaintable* icon_of(VermilionDiffChoice* self, int size) {
    if (self->icon == nullptr || self->icon_size != size) {
        g_clear_object(&self->icon);
        GtkWidget* widget = GTK_WIDGET(self);
        GtkIconTheme* theme =
            gtk_icon_theme_get_for_display(gtk_widget_get_display(widget)); // borrowed
        self->icon = gtk_icon_theme_lookup_icon(
            theme, self->icon_name, nullptr, size, gtk_widget_get_scale_factor(widget),
            gtk_widget_get_direction(widget), GTK_ICON_LOOKUP_FORCE_SYMBOLIC);
        self->icon_size = size;
    }
    return self->icon;
}

void snapshot_line(GtkSourceGutterRenderer* renderer, GtkSnapshot* snapshot,
                   GtkSourceGutterLines* lines, guint line) {
    VermilionDiffChoice* self = VERMILION_DIFF_CHOICE(renderer);
    if (!has_row(self, line)) {
        return;
    }
    GtkWidget* widget = GTK_WIDGET(renderer);
    const auto [top, height] = vermilion::ui::gutter_row(lines, line);
    if (height <= 0) { // a hidden row of a fold
        return;
    }
    const auto width = static_cast<float>(gtk_widget_get_width(widget));
    GdkRGBA ink;
    // The colour of the text: the gutter's own, that of the numbers, would look switched off.
    gtk_widget_get_color(GTK_WIDGET(gtk_source_gutter_renderer_get_view(renderer)), &ink);
    ink.alpha = self->on ? 1.0f : 0.35f;
    const bool under_pointer =
        self->on && (gtk_widget_get_state_flags(widget) & GTK_STATE_FLAG_PRELIGHT) != 0 &&
        gtk_source_gutter_lines_has_class(lines, line, "prelit") != FALSE;
    GskRoundedRect frame;
    const graphene_rect_t box =
        GRAPHENE_RECT_INIT(kGap, static_cast<float>(top) + kGap, width - 2 * kGap,
                           static_cast<float>(height) - 2 * kGap);
    gsk_rounded_rect_init_from_rect(&frame, &box, kCorner);
    GdkRGBA fill = ink;
    fill.alpha *= under_pointer ? 0.25f : 0.08f;
    gtk_snapshot_push_rounded_clip(snapshot, &frame);
    gtk_snapshot_append_color(snapshot, &fill, &box);
    gtk_snapshot_pop(snapshot);
    GdkRGBA edge = ink;
    edge.alpha *= 0.45f;
    const float widths[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const GdkRGBA edges[4] = {edge, edge, edge, edge};
    gtk_snapshot_append_border(snapshot, &frame, widths, edges);
    const int size = std::min({kIconSize, height - 4, static_cast<int>(width) - 4});
    if (size <= 0) {
        return;
    }
    gtk_snapshot_save(snapshot);
    const graphene_point_t at =
        GRAPHENE_POINT_INIT(static_cast<float>((static_cast<int>(width) - size) / 2),
                            static_cast<float>(top + (height - size) / 2));
    gtk_snapshot_translate(snapshot, &at);
    gtk_symbolic_paintable_snapshot_symbolic(GTK_SYMBOLIC_PAINTABLE(icon_of(self, size)), snapshot,
                                             size, size, &ink, 1);
    gtk_snapshot_restore(snapshot);
}

gboolean query_activatable(GtkSourceGutterRenderer* renderer, GtkTextIter* at,
                           GdkRectangle* /*area*/) {
    const VermilionDiffChoice* self = VERMILION_DIFF_CHOICE(renderer);
    return self->on && has_row(self, static_cast<std::size_t>(gtk_text_iter_get_line(at))) ? TRUE
                                                                                           : FALSE;
}

} // namespace

static void vermilion_diff_choice_finalize(GObject* object) {
    VermilionDiffChoice* self = VERMILION_DIFF_CHOICE(object);
    g_clear_pointer(&self->icon_name, g_free);
    g_clear_object(&self->icon);
    delete self->rows;
    G_OBJECT_CLASS(vermilion_diff_choice_parent_class)->finalize(object);
}

static void vermilion_diff_choice_class_init(VermilionDiffChoiceClass* klass) {
    G_OBJECT_CLASS(klass)->finalize = vermilion_diff_choice_finalize;
    GtkSourceGutterRendererClass* renderer = GTK_SOURCE_GUTTER_RENDERER_CLASS(klass);
    renderer->snapshot_line = snapshot_line;
    renderer->query_activatable = query_activatable;
}

static void vermilion_diff_choice_init(VermilionDiffChoice* self) {
    self->icon_name = nullptr;
    self->icon = nullptr;
    self->icon_size = 0;
    self->rows = new std::vector<std::size_t>();
    self->on = false;
}

namespace vermilion::ui {

GutterRow gutter_row(GtkSourceGutterLines* lines, guint row) {
    constexpr auto kMode = GTK_SOURCE_GUTTER_RENDERER_ALIGNMENT_MODE_CELL;
#if GTK_SOURCE_CHECK_VERSION(5, 16, 0)
    double top = 0.0;
    double height = 0.0;
    gtk_source_gutter_lines_get_line_extent(lines, row, kMode, &top, &height);
    return GutterRow{static_cast<int>(std::floor(top)), static_cast<int>(std::lround(height))};
#else
    GutterRow found;
    gtk_source_gutter_lines_get_line_yrange(lines, row, kMode, &found.top, &found.height);
    return found;
#endif
}

GtkWidget* diff_choice_renderer_new(const char* icon_name) {
    auto* self =
        static_cast<VermilionDiffChoice*>(g_object_new(vermilion_diff_choice_get_type(), nullptr));
    self->icon_name = g_strdup(icon_name);
    return GTK_WIDGET(self);
}

void diff_choice_renderer_set_rows(GtkWidget* renderer, std::vector<std::size_t> rows, bool on) {
    VermilionDiffChoice* self = VERMILION_DIFF_CHOICE(renderer);
    *self->rows = std::move(rows);
    self->on = on;
    gtk_widget_queue_draw(renderer);
}

bool diff_choice_renderer_has(GtkWidget* renderer, std::size_t row) {
    return has_row(VERMILION_DIFF_CHOICE(renderer), row);
}

bool diff_choice_renderer_on(GtkWidget* renderer) {
    return VERMILION_DIFF_CHOICE(renderer)->on;
}

} // namespace vermilion::ui
