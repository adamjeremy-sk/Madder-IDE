// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the print preview shows: the pages as they are laid out and drawn, and the state of the bar.

#include "ui/print_preview_window.h"

#include <cairo.h>
#include <gtk/gtk.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

#include "core/translate.h"
#include "core/zoom.h"
#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

namespace {

constexpr double kPixelsPerPoint = 96.0 / 72.0; // at 100 %

// After the drawing of the windows, so that this one says meanwhile how far it is, and before the
// measuring that a text view does of the lines out of sight (GTK's priority for that is
// GDK_PRIORITY_REDRAW + 5), which would hold the preview of a text just opened up for seconds.
constexpr int kWorkPriority = GDK_PRIORITY_REDRAW + 2;

// Draws a page on white at `scale` pixels per point, `factor` device pixels to a pixel.
gtkx::ObjectPtr<GdkTexture> page_texture(PrintLayout& layout, std::size_t page,
                                         const PrintPaper& paper, double scale, int factor) {
    const int width = std::max(1, static_cast<int>(paper.width * scale * factor + 0.5));
    const int height = std::max(1, static_cast<int>(paper.height * scale * factor + 0.5));
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, width, height);
    cairo_t* cr = cairo_create(surface);
    cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
    cairo_paint(cr);
    cairo_scale(cr, scale * factor, scale * factor);
    layout.draw(cr, page);
    cairo_destroy(cr);
    cairo_surface_flush(surface);
    const std::size_t stride = static_cast<std::size_t>(cairo_image_surface_get_stride(surface));
    GBytes* bytes = g_bytes_new(cairo_image_surface_get_data(surface),
                                stride * static_cast<std::size_t>(height)); // copies
    cairo_surface_destroy(surface);
    auto texture = gtkx::ObjectPtr<GdkTexture>::adopt(
        gdk_memory_texture_new(width, height, GDK_MEMORY_DEFAULT, bytes, stride));
    g_bytes_unref(bytes);
    return texture;
}

} // namespace

std::size_t PrintPreviewWindow::pages() const {
    return layout_ && layout_->done() ? layout_->pages() : 0;
}

void PrintPreviewWindow::refresh() {
    updating_ = true;
    const PrintOptions& options = setup_.options();
    gtk_check_button_set_active(GTK_CHECK_BUTTON(colours_), options.colours ? TRUE : FALSE);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(numbers_), options.line_numbers ? TRUE : FALSE);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(header_), options.header ? TRUE : FALSE);
    updating_ = false;
    const gtkx::ObjectPtr<GtkPageSetup> page_setup = setup_.page_setup();
    paper_ = paper_of(page_setup.get(), 100.0);
    PrintLook look = document_.look;
    look.options = options;
    layout_ = std::make_unique<PrintLayout>(*document_.text, part_, std::move(look), paper_,
                                            print_context());
    lay_out();
}

// One slice now, so that a short document is there at once, and the others from the main loop.
void PrintPreviewWindow::lay_out() {
    if (layout_->step()) {
        laid_out();
    } else if (work_ == 0) {
        work_ = g_idle_add_full(kWorkPriority, &PrintPreviewWindow::on_work, this, nullptr);
    }
    update_bar();
}

gboolean PrintPreviewWindow::on_work(gpointer self) {
    auto* preview = static_cast<PrintPreviewWindow*>(self);
    if (preview->layout_->step()) {
        preview->work_ = 0;
        preview->laid_out();
        preview->update_bar();
        return G_SOURCE_REMOVE;
    }
    preview->update_bar();
    return G_SOURCE_CONTINUE;
}

void PrintPreviewWindow::laid_out() {
    page_ = std::min(page_, pages() - 1);
    draw();
}

void PrintPreviewWindow::go_to(std::size_t page) {
    if (page >= pages() || page == page_) {
        return;
    }
    page_ = page;
    draw();
    gtk_adjustment_set_value(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(desk_)), 0.0);
    update_bar();
}

void PrintPreviewWindow::set_zoom(int percent) {
    zoom_ = percent;
    draw();
    update_bar();
}

int PrintPreviewWindow::shown() const {
    return static_cast<int>(scale() / kPixelsPerPoint * 100.0 + 0.5);
}

// Pixels per point: the zoom, or what brings the whole sheet into the window.
double PrintPreviewWindow::scale() const {
    if (zoom_ != 0) {
        return kPixelsPerPoint * zoom_ / 100.0;
    }
    const auto room = [](GtkAdjustment* adjustment, int otherwise) {
        const double page = gtk_adjustment_get_page_size(adjustment);
        return (page > 1.0 ? page : otherwise) - 2 * kDeskMargin - 2;
    };
    GtkScrolledWindow* desk = GTK_SCROLLED_WINDOW(desk_);
    const double wide = room(gtk_scrolled_window_get_hadjustment(desk), kOpenWidth) / paper_.width;
    const double high =
        room(gtk_scrolled_window_get_vadjustment(desk), kOpenHeight - 90) / paper_.height;
    return std::clamp(std::min(wide, high), kPixelsPerPoint * 0.1, kPixelsPerPoint * 3.0);
}

void PrintPreviewWindow::draw() {
    if (pages() == 0) {
        return;
    }
    const double scale = this->scale();
    const gtkx::ObjectPtr<GdkTexture> texture = page_texture(
        *layout_, page_, paper_, scale, gtk_widget_get_scale_factor(GTK_WIDGET(window_)));
    gtk_picture_set_paintable(GTK_PICTURE(sheet_), GDK_PAINTABLE(texture.get()));
    gtk_widget_set_visible(sheet_, TRUE);
    gtk_widget_set_size_request(sheet_, static_cast<int>(paper_.width * scale + 0.5),
                                static_cast<int>(paper_.height * scale + 0.5));
}

void PrintPreviewWindow::update_bar() {
    const std::size_t count = pages();
    const bool ready = count != 0;
    updating_ = true;
    gtk_spin_button_set_range(GTK_SPIN_BUTTON(number_), 1,
                              static_cast<double>(std::max<std::size_t>(count, 1)));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(number_), static_cast<double>(page_ + 1));
    updating_ = false;
    // Translators: behind "Page" and the box with its number: "Page [3] of 12".
    std::string text = fill(tr("of {count}"), {{"count", std::to_string(count)}});
    if (!ready) {
        const int percent = layout_ ? static_cast<int>(layout_->progress() * 100.0) : 0;
        text = fill(tr("Laying out: {percent}%"), {{"percent", std::to_string(percent)}});
    }
    gtk_label_set_text(GTK_LABEL(count_), text.c_str());
    gtk_widget_set_sensitive(previous_, ready && page_ > 0);
    gtk_widget_set_sensitive(next_, ready && page_ + 1 < count);
    gtk_widget_set_sensitive(number_, count > 1);
    gtk_widget_set_sensitive(zoom_out_, ready && shown() > kZoomLeast);
    gtk_widget_set_sensitive(zoom_in_, ready && shown() < kZoomMost);
    gtk_widget_set_sensitive(whole_, ready && zoom_ != 0);
    gtk_widget_set_sensitive(print_button_, ready);
}

} // namespace vermilion::ui
