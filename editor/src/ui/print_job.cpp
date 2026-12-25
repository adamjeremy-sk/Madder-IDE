// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A GtkPrintOperation whose pages PrintLayout draws.

#include "ui/print_job.h"

#include <gtk/gtk.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>

#include "core/print_options.h"
#include "core/translate.h"
#include "ui/gtkx/signal.h"
#include "ui/gtkx/string.h"
#include "ui/window_title.h"

namespace vermilion::ui {

namespace {

// The name that the dialog offers for a PDF file: the document's, without its extension.
std::string file_stem(const std::string& name) {
    const std::string::size_type dot = name.rfind('.');
    std::string stem = dot == std::string::npos || dot == 0 ? name : name.substr(0, dot);
    std::replace(stem.begin(), stem.end(), '/', '-');
    return stem;
}

// The file that the settings name, as it is shown, or an empty text when they name a printer.
std::string written_file(GtkPrintSettings* settings) {
    const char* uri = gtk_print_settings_get(settings, GTK_PRINT_SETTINGS_OUTPUT_URI);
    if (uri == nullptr) {
        return "";
    }
    const std::string path = gtkx::take_string(g_filename_from_uri(uri, nullptr, nullptr));
    return path.empty() ? uri : gtkx::take_string(g_filename_display_name(path.c_str()));
}

} // namespace

PrintPaper paper_of(GtkPageSetup* page_setup, double scale_percent) {
    return print_paper(gtk_page_setup_get_paper_width(page_setup, GTK_UNIT_POINTS),
                       gtk_page_setup_get_paper_height(page_setup, GTK_UNIT_POINTS), PrintPaper{},
                       scale_percent / 100.0);
}

PrintJob::PrintJob(Document document, PrintSetup& setup, std::function<void(const Outcome&)> ended)
    : document_(std::move(document)), setup_(setup), ended_(std::move(ended)),
      operation_(gtkx::ObjectPtr<GtkPrintOperation>::adopt(gtk_print_operation_new())),
      part_(document_.text->all()) {
    GtkPrintOperation* operation = operation_.get();
    gtk_print_operation_set_allow_async(operation, TRUE);
    gtk_print_operation_set_unit(operation, GTK_UNIT_POINTS);
    gtk_print_operation_set_use_full_page(operation, TRUE); // the edges are ours
    gtk_print_operation_set_embed_page_setup(operation, TRUE);
    gtk_print_operation_set_support_selection(operation, TRUE);
    gtk_print_operation_set_has_selection(operation, document_.text->has_selection());
    gtk_print_operation_set_show_progress(operation, TRUE);
    gtk_print_operation_set_job_name(operation, document_.look.name.c_str());
    gtk_print_operation_set_custom_tab_label(operation, tr("Text"));
    const gtkx::ObjectPtr<GtkPrintSettings> settings = setup_.settings();
    gtk_print_settings_set(settings.get(), GTK_PRINT_SETTINGS_OUTPUT_BASENAME,
                           file_stem(document_.look.name).c_str());
    gtk_print_operation_set_print_settings(operation, settings.get());
    const gtkx::ObjectPtr<GtkPageSetup> page_setup = setup_.page_setup();
    gtk_print_operation_set_default_page_setup(operation, page_setup.get());
    connect_signals();
}

PrintJob::~PrintJob() {
    signals_.clear();
    if (options_ != nullptr) { // the dialog is open: this ends it as its Cancel does
        g_signal_emit_by_name(gtk_widget_get_root(options_), "response", GTK_RESPONSE_CANCEL);
        g_clear_weak_pointer(&options_);
    }
    gtk_print_operation_cancel(operation_.get());
}

void PrintJob::connect_signals() {
    GtkPrintOperation* operation = operation_.get();
    signals_.push_back(gtkx::connect<GObject*(GtkPrintOperation*)>(
        operation, "create-custom-widget",
        [this](GtkPrintOperation*) { return G_OBJECT(build_options()); }));
    signals_.push_back(gtkx::connect<void(GtkPrintOperation*, GtkWidget*)>(
        operation, "custom-widget-apply",
        [this](GtkPrintOperation*, GtkWidget*) { read_options(); }));
    signals_.push_back(gtkx::connect<void(GtkPrintOperation*, GtkPrintContext*)>(
        operation, "begin-print",
        [this](GtkPrintOperation*, GtkPrintContext* context) { begin(context); }));
    signals_.push_back(gtkx::connect<gboolean(GtkPrintOperation*, GtkPrintContext*)>(
        operation, "paginate",
        [this](GtkPrintOperation*, GtkPrintContext*) { return paginate() ? TRUE : FALSE; }));
    signals_.push_back(gtkx::connect<void(GtkPrintOperation*, GtkPrintContext*, int)>(
        operation, "draw-page", [this](GtkPrintOperation*, GtkPrintContext* context, int page) {
            if (layout_) {
                layout_->draw(gtk_print_context_get_cairo_context(context),
                              static_cast<std::size_t>(page));
            }
        }));
    signals_.push_back(gtkx::connect<gboolean(GtkPrintOperation*, GtkPrintOperationPreview*,
                                              GtkPrintContext*, GtkWindow*)>(
        operation, "preview",
        [this](GtkPrintOperation*, GtkPrintOperationPreview* object, GtkPrintContext* context,
               GtkWindow*) { return preview(object, context) ? TRUE : FALSE; }));
    signals_.push_back(gtkx::connect<void(GtkPrintOperation*, GtkPrintOperationResult)>(
        operation, "done",
        [this](GtkPrintOperation*, GtkPrintOperationResult result) { done(result); }));
    signals_.push_back(gtkx::connect<void(GtkPrintOperation*)>(
        operation, "status-changed", [this](GtkPrintOperation*) { look_at_status(); }));
}

// The tab's content: floating, the dialog takes it over.
GtkWidget* PrintJob::build_options() {
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);
    gtk_widget_set_margin_top(box, 12);
    gtk_widget_set_margin_bottom(box, 12);
    const auto tick = [box](const char* label, bool on) {
        GtkWidget* check = gtk_check_button_new_with_mnemonic(label); // floating: the box has it
        gtk_check_button_set_active(GTK_CHECK_BUTTON(check), on ? TRUE : FALSE);
        gtk_box_append(GTK_BOX(box), check);
        return check;
    };
    const PrintOptions& options = setup_.options();
    colours_ = tick(tr(kPrintColoursLabel), options.colours);
    numbers_ = tick(tr(kPrintNumbersLabel), options.line_numbers);
    header_ = tick(tr(kPrintHeaderLabel), options.header);
    g_set_weak_pointer(&options_, box);
    return box;
}

void PrintJob::read_options() {
    PrintOptions options;
    options.colours = gtk_check_button_get_active(GTK_CHECK_BUTTON(colours_)) != FALSE;
    options.line_numbers = gtk_check_button_get_active(GTK_CHECK_BUTTON(numbers_)) != FALSE;
    options.header = gtk_check_button_get_active(GTK_CHECK_BUTTON(header_)) != FALSE;
    setup_.set_options(options);
}

void PrintJob::begin(GtkPrintContext* context) {
    GtkPrintSettings* settings = gtk_print_operation_get_print_settings(operation_.get());
    const bool selection = settings != nullptr && gtk_print_settings_get_print_pages(settings) ==
                                                      GTK_PRINT_PAGES_SELECTION;
    if (selection && document_.text->has_selection()) {
        part_ = document_.text->selection();
    }
    GtkPageSetup* page_setup = gtk_print_context_get_page_setup(context); // borrowed
    setup_.take(settings, page_setup);
    setup_.save();
    if (previewing_) {
        gtk_print_operation_set_n_pages(operation_.get(), 1); // no page of GTK's preview is drawn
        return;
    }
    PrintPaper hard;
    gtk_print_context_get_hard_margins(context, &hard.top, &hard.bottom, &hard.left, &hard.right);
    const double scale = settings != nullptr ? gtk_print_settings_get_scale(settings) : 100.0;
    PrintLook look = document_.look;
    look.options = setup_.options();
    layout_ = std::make_unique<PrintLayout>(*document_.text, part_, std::move(look),
                                            print_paper(gtk_print_context_get_width(context),
                                                        gtk_print_context_get_height(context), hard,
                                                        scale / 100.0),
                                            print_context());
}

bool PrintJob::paginate() {
    if (!layout_) {
        return true;
    }
    if (!layout_->step()) {
        return false;
    }
    gtk_print_operation_set_n_pages(operation_.get(), static_cast<int>(layout_->pages()));
    return true;
}

// Our own preview takes the place of GTK's, which writes the text to a file and starts another
// program: this ends GTK's as soon as it is ready, and done() tells of it.
bool PrintJob::preview(GtkPrintOperationPreview* preview, GtkPrintContext* context) {
    previewing_ = true;
    // GTK ends the program for a preview without a place to draw, though nothing is drawn there.
    cairo_surface_t* surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t* cr = cairo_create(surface);
    gtk_print_context_set_cairo_context(context, cr, 72.0, 72.0); // takes its own reference
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    signals_.push_back(gtkx::connect<void(GtkPrintOperationPreview*, GtkPrintContext*)>(
        preview, "ready", [](GtkPrintOperationPreview* ready, GtkPrintContext*) {
            gtk_print_operation_preview_end_preview(ready);
        }));
    return true;
}

void PrintJob::start(GtkWindow* parent, GtkPrintOperationAction action) {
    GError* raw = nullptr;
    const GtkPrintOperationResult result =
        gtk_print_operation_run(operation_.get(), action, parent, &raw);
    // An error is told by "done" as well, so it is read there.
    g_clear_error(&raw);
    (void)result;
}

void PrintJob::done(GtkPrintOperationResult result) {
    Outcome outcome;
    outcome.part = part_;
    if (previewing_) {
        outcome.end = End::Previewed;
    } else if (result == GTK_PRINT_OPERATION_RESULT_APPLY) {
        outcome.pages = layout_ ? layout_->pages() : 0;
        outcome.detail = written_file(gtk_print_operation_get_print_settings(operation_.get()));
        outcome.end = outcome.detail.empty() ? End::Printed : End::Written;
        on_its_way_ = outcome;
        look_at_status();
        return;
    } else if (result == GTK_PRINT_OPERATION_RESULT_ERROR) {
        GError* raw = nullptr;
        gtk_print_operation_get_error(operation_.get(), &raw);
        const std::unique_ptr<GError, decltype(&g_error_free)> error(raw, &g_error_free);
        outcome.end = End::Failed;
        outcome.detail = error ? error->message : tr("unknown error");
    }
    finish(outcome);
}

// "done" comes when the last page is drawn, while they are still on their way.
void PrintJob::look_at_status() {
    if (!on_its_way_) {
        return;
    }
    const GtkPrintStatus status = gtk_print_operation_get_status(operation_.get());
    if (status < GTK_PRINT_STATUS_PENDING) {
        return;
    }
    Outcome outcome = *on_its_way_;
    on_its_way_.reset();
    if (status == GTK_PRINT_STATUS_FINISHED_ABORTED) {
        outcome.end = End::Failed;
        outcome.detail = gtk_print_operation_get_status_string(operation_.get());
    }
    finish(outcome);
}

void PrintJob::finish(Outcome outcome) {
    const std::function<void(const Outcome&)> ended = std::move(ended_);
    ended_ = nullptr;
    if (ended) {
        ended(outcome); // may destroy this object
    }
}

} // namespace vermilion::ui
