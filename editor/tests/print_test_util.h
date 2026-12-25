// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the tests of printing share: documents, a short wait and the pixels of a page.

#pragma once

#include <cairo.h>
#include <gtksourceview/gtksource.h>

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "ui/gtkx/object_ptr.h"
#include "ui/print_layout.h"
#include "ui/print_text.h"

namespace print_test {

using vermilion::gtkx::ObjectPtr;

inline bool display() {
    static const bool ready = gtk_init_check() != FALSE;
    return ready;
}

inline bool pump_until(const std::function<bool()>& done, int seconds = 20) {
    const gint64 end = g_get_monotonic_time() + seconds * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < end) {
        if (g_main_context_iteration(nullptr, FALSE) == FALSE) {
            g_usleep(500);
        }
    }
    return done();
}

// A document in the language with this id ("" for none).
inline ObjectPtr<GtkSourceBuffer> document(const std::string& text, const char* language = "") {
    auto buffer = ObjectPtr<GtkSourceBuffer>::adopt(gtk_source_buffer_new(nullptr));
    gtk_source_buffer_set_language(buffer.get(),
                                   gtk_source_language_manager_get_language(
                                       gtk_source_language_manager_get_default(), language));
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(buffer.get()), text.c_str(),
                             static_cast<int>(text.size()));
    return buffer;
}

inline void select(GtkSourceBuffer* buffer, int begin, int end) {
    GtkTextIter from;
    GtkTextIter to;
    gtk_text_buffer_get_iter_at_offset(GTK_TEXT_BUFFER(buffer), &from, begin);
    gtk_text_buffer_get_iter_at_offset(GTK_TEXT_BUFFER(buffer), &to, end);
    gtk_text_buffer_select_range(GTK_TEXT_BUFFER(buffer), &from, &to);
}

// GTK's print dialog (borrowed), once it is there; null after a long wait.
inline GtkWindow* print_dialog() {
    GtkWindow* found = nullptr;
    pump_until([&found] {
        GListModel* windows = gtk_window_get_toplevels(); // borrowed
        for (guint i = 0; i < g_list_model_get_n_items(windows); ++i) {
            g_autoptr(GObject) window = G_OBJECT(g_list_model_get_item(windows, i));
            if (std::string(G_OBJECT_TYPE_NAME(window)) == "GtkPrintUnixDialog" &&
                gtk_widget_get_mapped(GTK_WIDGET(window)) != FALSE) {
                found = GTK_WINDOW(window);
            }
        }
        return found != nullptr;
    });
    return found;
}

// Presses the dialog's Print, but only once "Print to File" is chosen there: a test must never
// print on the printer of the person who runs it. False when it is not.
inline bool press_print(GtkWindow* dialog) {
    const bool file = pump_until([dialog] {
        g_autoptr(GObject) printer = nullptr;
        gboolean is_virtual = FALSE;
        g_object_get(dialog, "selected-printer", &printer, nullptr);
        if (printer != nullptr) {
            g_object_get(printer, "is-virtual", &is_virtual, nullptr);
        }
        return is_virtual != FALSE;
    });
    if (file) {
        g_signal_emit_by_name(dialog, "response", GTK_RESPONSE_OK);
    }
    return file;
}

// `count` lines "line 1", "line 2", ...
inline std::string lines(int count) {
    std::string text;
    for (int i = 1; i <= count; ++i) {
        text += "line " + std::to_string(i) + "\n";
    }
    return text;
}

// An A4 sheet with the usual edges.
inline vermilion::PrintPaper a4() {
    return vermilion::print_paper(595.0, 842.0, vermilion::PrintPaper{}, 1.0);
}

// A page on white, a pixel for each point.
class Sheet {
public:
    Sheet(vermilion::ui::PrintLayout& layout, std::size_t page, const vermilion::PrintPaper& paper)
        : width_(static_cast<int>(paper.width)), height_(static_cast<int>(paper.height)),
          surface_(cairo_image_surface_create(CAIRO_FORMAT_RGB24, width_, height_)) {
        cairo_t* cr = cairo_create(surface_);
        cairo_set_source_rgb(cr, 1.0, 1.0, 1.0);
        cairo_paint(cr);
        layout.draw(cr, page);
        cairo_destroy(cr);
        cairo_surface_flush(surface_);
    }
    ~Sheet() { cairo_surface_destroy(surface_); }
    Sheet(const Sheet&) = delete;
    Sheet& operator=(const Sheet&) = delete;

    int width() const { return width_; }
    int height() const { return height_; }

    // The pixels in the box that are not white; with `coloured`, only those that are not grey.
    int ink(int x0, int y0, int x1, int y1, bool coloured = false) const {
        const unsigned char* data = cairo_image_surface_get_data(surface_);
        const int stride = cairo_image_surface_get_stride(surface_);
        int count = 0;
        for (int y = std::max(y0, 0); y < std::min(y1, height_); ++y) {
            for (int x = std::max(x0, 0); x < std::min(x1, width_); ++x) {
                const unsigned char* pixel = data + y * stride + x * 4;
                const int low = std::min({pixel[0], pixel[1], pixel[2]});
                const int high = std::max({pixel[0], pixel[1], pixel[2]});
                if (coloured ? high - low > 60 : low < 200) {
                    ++count;
                }
            }
        }
        return count;
    }
    int ink(bool coloured = false) const { return ink(0, 0, width_, height_, coloured); }

private:
    int width_;
    int height_;
    cairo_surface_t* surface_;
};

} // namespace print_test
