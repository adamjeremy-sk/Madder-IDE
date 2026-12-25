// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// File > Print Preview: the pages as they come out of the printer.

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <vector>

#include "ui/glib_timer.h"
#include "ui/gtkx/signal.h"
#include "ui/print_job.h"
#include "ui/print_layout.h"
#include "ui/print_setup.h"

namespace vermilion::ui {

// A window with one page at a time, drawn by the PrintLayout that prints it, on the paper that
// PrintSetup remembers. Nothing is written to the disk. A long document is laid out while the
// window is already there, a slice at a time. The ticks of the print dialog are here too, and
// change the page at once. GTK owns the window; destroy this object when it is destroyed. Main loop
// only.
//
// Keys: Page Up and Page Down the previous and the next page, Ctrl+Home and Ctrl+End the first and
// the last, Ctrl+Plus, Ctrl+Minus and Ctrl+0 (the whole page) for the zoom, Ctrl+P prints, Escape
// closes.
class PrintPreviewWindow {
public:
    // `parent` and `setup` are borrowed; the window goes with its parent. `print` is called for
    // Print...
    PrintPreviewWindow(GtkWindow* parent, PrintSetup& setup, std::function<void()> print);

    ~PrintPreviewWindow();
    PrintPreviewWindow(const PrintPreviewWindow&) = delete;
    PrintPreviewWindow& operator=(const PrintPreviewWindow&) = delete;

    GtkWindow* window() const { return window_; }

    // Shows the first page of a document, or of its selection, and brings the window forward.
    void show(PrintJob::Document document, const PrintPart& part);
    const PrintJob::Document& document() const { return document_; }

    // The page on the screen, from 0; the pages there are, 0 while they are still laid out.
    std::size_t page() const { return page_; }
    std::size_t pages() const;
    void go_to(std::size_t page);

    // The zoom in percent; 0 while the whole page is shown.
    int zoom() const { return zoom_; }
    void set_zoom(int percent);

    // Lays the document out again, as after a change of the ticks or of the paper.
    void refresh();

private:
    static constexpr int kOpenWidth = 860;
    static constexpr int kOpenHeight = 860;
    static constexpr int kDeskMargin = 16; // around the sheet, in pixels

    void build();
    GtkWidget* build_bar();
    GtkWidget* build_ticks();
    void add_keys();
    void lay_out();
    static gboolean on_work(gpointer self);
    void laid_out();
    void draw();
    void update_bar();
    void take_ticks();
    double scale() const;
    int shown() const; // the scale in percent

    GtkWindow* window_ = nullptr; // borrowed; GTK owns it
    PrintSetup& setup_;           // borrowed
    std::function<void()> print_;
    PrintJob::Document document_;
    PrintPart part_;
    PrintPaper paper_;
    std::unique_ptr<PrintLayout> layout_;
    std::size_t page_ = 0;
    int zoom_ = 0;
    GtkWidget* previous_ = nullptr; // the widgets are the window's
    GtkWidget* next_ = nullptr;
    GtkWidget* number_ = nullptr;
    GtkWidget* count_ = nullptr;
    GtkWidget* zoom_in_ = nullptr;
    GtkWidget* zoom_out_ = nullptr;
    GtkWidget* whole_ = nullptr;
    GtkWidget* print_button_ = nullptr;
    GtkWidget* colours_ = nullptr;
    GtkWidget* numbers_ = nullptr;
    GtkWidget* header_ = nullptr;
    GtkWidget* desk_ = nullptr;  // the scrolled window
    GtkWidget* sheet_ = nullptr; // the page's picture
    std::vector<gtkx::SignalConnection> signals_;
    bool updating_ = false; // the program, not the person, changes a widget
    guint work_ = 0;        // the source that lays the text out, a slice at a time
    GlibTimer redraw_;      // after a change of the window's size
};

} // namespace vermilion::ui
