// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The window of the print preview: its bar, its ticks and its keys. What it shows is in
// print_preview_pages.cpp.

#include "ui/print_preview_window.h"

#include <gtk/gtk.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "core/translate.h"
#include "core/window_size.h"
#include "core/zoom.h"
#include "ui/start_size.h"
#include "ui/window_title.h"

namespace vermilion::ui {

namespace {

constexpr unsigned kRedrawMs = 60;

// Adds a key of `controller` that calls `run`.
void add_key(GtkEventController* controller, guint key, GdkModifierType modifiers,
             std::function<void()> run) {
    auto held = std::make_unique<std::function<void()>>(std::move(run));
    GtkShortcutAction* action = gtk_callback_action_new(
        [](GtkWidget*, GVariant*, gpointer data) -> gboolean {
            (*static_cast<std::function<void()>*>(data))();
            return TRUE;
        },
        held.release(), [](gpointer data) { delete static_cast<std::function<void()>*>(data); });
    gtk_shortcut_controller_add_shortcut(
        GTK_SHORTCUT_CONTROLLER(controller),
        gtk_shortcut_new(gtk_keyval_trigger_new(key, modifiers), action)); // takes both
}

} // namespace

PrintPreviewWindow::PrintPreviewWindow(GtkWindow* parent, PrintSetup& setup,
                                       std::function<void()> print)
    : window_(GTK_WINDOW(gtk_window_new())), setup_(setup), print_(std::move(print)) {
    gtk_window_set_title(window_, window_title(tr("Print Preview")).c_str());
    if (parent != nullptr) {
        gtk_window_set_transient_for(window_, parent);
        gtk_window_set_destroy_with_parent(window_, TRUE);
    }
    const WindowSize size = fit_window_size({kOpenWidth, kOpenHeight}, rooms_for(window_));
    gtk_window_set_default_size(window_, size.width, size.height);
    gtk_widget_add_css_class(GTK_WIDGET(window_), "vm-main");
    gtk_widget_add_css_class(GTK_WIDGET(window_), "vm-preview");
    build();
    add_keys();
    update_bar();
}

PrintPreviewWindow::~PrintPreviewWindow() {
    if (work_ != 0) {
        g_source_remove(work_);
    }
}

GtkWidget* PrintPreviewWindow::build_bar() {
    GtkWidget* bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_widget_add_css_class(bar, "vm-preview-bar");
    const auto button = [this, bar](const char* label, const char* tooltip,
                                    std::function<void()> run) {
        GtkWidget* made = gtk_button_new_with_mnemonic(label); // floating: the bar takes it over
        gtk_widget_set_tooltip_text(made, tooltip);
        signals_.push_back(gtkx::connect<void(GtkButton*)>(
            made, "clicked", [run = std::move(run)](GtkButton*) { run(); }));
        gtk_box_append(GTK_BOX(bar), made);
        return made;
    };
    previous_ =
        button(tr("_Previous"), tr("Previous page (Page Up)"), [this] { go_to(page_ - 1); });
    next_ = button(tr("_Next"), tr("Next page (Page Down)"), [this] { go_to(page_ + 1); });
    gtk_box_append(GTK_BOX(bar), gtk_label_new(tr("Page")));
    number_ = gtk_spin_button_new_with_range(1, 1, 1);
    signals_.push_back(
        gtkx::connect<void(GtkSpinButton*)>(number_, "value-changed", [this](GtkSpinButton* spin) {
            if (!updating_) {
                go_to(static_cast<std::size_t>(gtk_spin_button_get_value_as_int(spin) - 1));
            }
        }));
    gtk_box_append(GTK_BOX(bar), number_);
    count_ = gtk_label_new("");
    gtk_box_append(GTK_BOX(bar), count_);
    GtkWidget* gap = gtk_label_new("");
    gtk_widget_set_hexpand(gap, TRUE);
    gtk_box_append(GTK_BOX(bar), gap);
    zoom_out_ = button(tr("Zoom _Out"), tr("Smaller (Ctrl+Minus)"),
                       [this] { set_zoom(zoom_out(shown())); });
    zoom_in_ =
        button(tr("Zoom _In"), tr("Larger (Ctrl+Plus)"), [this] { set_zoom(zoom_in(shown())); });
    whole_ = button(tr("_Whole Page"), tr("Fit the page into the window (Ctrl+0)"),
                    [this] { set_zoom(0); });
    print_button_ = button(tr("P_rint…"), tr("Print these pages (Ctrl+P)"), [this] { print_(); });
    button(tr("Clo_se"), tr("Close the preview (Escape)"), [this] { gtk_window_destroy(window_); });
    return bar;
}

GtkWidget* PrintPreviewWindow::build_ticks() {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 18);
    gtk_widget_add_css_class(row, "vm-preview-bar");
    const auto tick = [this, row](const char* label) {
        GtkWidget* check = gtk_check_button_new_with_mnemonic(label); // floating: the row has it
        gtk_box_append(GTK_BOX(row), check);
        signals_.push_back(gtkx::connect<void(GtkCheckButton*)>(
            check, "toggled", [this](GtkCheckButton*) { take_ticks(); }));
        return check;
    };
    colours_ = tick(tr(kPrintColoursLabel));
    numbers_ = tick(tr(kPrintNumbersLabel));
    header_ = tick(tr(kPrintHeaderLabel));
    return row;
}

void PrintPreviewWindow::build() {
    sheet_ = gtk_picture_new();
    gtk_widget_add_css_class(sheet_, "vm-preview-sheet");
    gtk_widget_set_visible(sheet_, FALSE); // until there is a page on it
    gtk_widget_set_halign(sheet_, GTK_ALIGN_CENTER);
    gtk_widget_set_valign(sheet_, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_start(sheet_, kDeskMargin);
    gtk_widget_set_margin_end(sheet_, kDeskMargin);
    gtk_widget_set_margin_top(sheet_, kDeskMargin);
    gtk_widget_set_margin_bottom(sheet_, kDeskMargin);
    desk_ = gtk_scrolled_window_new();
    gtk_widget_add_css_class(desk_, "vm-preview-desk");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(desk_), sheet_);
    gtk_widget_set_vexpand(desk_, TRUE);
    gtk_widget_set_focusable(desk_, TRUE);
    for (GtkAdjustment* room : {gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(desk_)),
                                gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(desk_))}) {
        signals_.push_back(gtkx::connect<void(GObject*, GParamSpec*)>(
            room, "notify::page-size", [this](GObject*, GParamSpec*) {
                if (zoom_ == 0) {
                    redraw_.start(kRedrawMs, [this] { draw(); });
                }
            }));
    }
    GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(root), build_bar());
    gtk_box_append(GTK_BOX(root), build_ticks());
    gtk_box_append(GTK_BOX(root), desk_);
    gtk_window_set_child(window_, root);
    gtk_window_set_focus(window_, desk_);
}

void PrintPreviewWindow::add_keys() {
    GtkEventController* keys = gtk_shortcut_controller_new(); // floating: the window takes it
    gtk_event_controller_set_propagation_phase(keys, GTK_PHASE_CAPTURE);
    const auto none = static_cast<GdkModifierType>(0);
    add_key(keys, GDK_KEY_Page_Up, none, [this] { go_to(page_ - 1); });
    add_key(keys, GDK_KEY_Page_Down, none, [this] { go_to(page_ + 1); });
    add_key(keys, GDK_KEY_Home, GDK_CONTROL_MASK, [this] { go_to(0); });
    add_key(keys, GDK_KEY_End, GDK_CONTROL_MASK, [this] { go_to(pages() - 1); });
    for (const guint key : {GDK_KEY_plus, GDK_KEY_equal, GDK_KEY_KP_Add}) {
        add_key(keys, key, GDK_CONTROL_MASK, [this] { set_zoom(zoom_in(shown())); });
    }
    for (const guint key : {GDK_KEY_minus, GDK_KEY_KP_Subtract}) {
        add_key(keys, key, GDK_CONTROL_MASK, [this] { set_zoom(zoom_out(shown())); });
    }
    for (const guint key : {GDK_KEY_0, GDK_KEY_KP_0}) {
        add_key(keys, key, GDK_CONTROL_MASK, [this] { set_zoom(0); });
    }
    add_key(keys, GDK_KEY_p, GDK_CONTROL_MASK, [this] {
        if (layout_ && layout_->done()) {
            print_();
        }
    });
    add_key(keys, GDK_KEY_Escape, none, [this] { gtk_window_destroy(window_); });
    gtk_widget_add_controller(GTK_WIDGET(window_), keys);
}

void PrintPreviewWindow::show(PrintJob::Document document, const PrintPart& part) {
    document_ = std::move(document);
    part_ = part;
    page_ = 0;
    zoom_ = 0;
    refresh();
    gtk_window_present(window_);
}

void PrintPreviewWindow::take_ticks() {
    if (updating_ || document_.text == nullptr) {
        return;
    }
    PrintOptions options;
    options.colours = gtk_check_button_get_active(GTK_CHECK_BUTTON(colours_)) != FALSE;
    options.line_numbers = gtk_check_button_get_active(GTK_CHECK_BUTTON(numbers_)) != FALSE;
    options.header = gtk_check_button_get_active(GTK_CHECK_BUTTON(header_)) != FALSE;
    setup_.set_options(options);
    setup_.save();
    refresh();
}

} // namespace vermilion::ui
