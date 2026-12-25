// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// print.ini: the ticks, the paper and the printer.

#include "ui/print_setup.h"

#include <gtk/gtk.h>

#include <string>
#include <utility>

#include "core/editor_program.h"
#include "core/log.h"
#include "core/result.h"
#include "ui/gtkx/string.h"

namespace vermilion::ui {

namespace {

constexpr const char* kPageGroup = "page";
constexpr const char* kColours = "colours";
constexpr const char* kLineNumbers = "line_numbers";
constexpr const char* kHeader = "header";

constexpr const char* kPaperGroup = "paper";
constexpr const char* kPaperName = "name"; // GTK's name: "iso_a4", "na_letter"
constexpr const char* kPaperWidth = "width_mm";
constexpr const char* kPaperHeight = "height_mm";
constexpr const char* kLandscape = "landscape";

// The keys of GtkPrintSettings that are kept, as they are.
constexpr const char* kPrinterGroup = "printer";
constexpr const char* kKept[] = {GTK_PRINT_SETTINGS_PRINTER, GTK_PRINT_SETTINGS_DUPLEX,
                                 GTK_PRINT_SETTINGS_USE_COLOR, GTK_PRINT_SETTINGS_QUALITY};

// The side of a sheet that a paper of no known name may have, in millimetres.
constexpr int kLeastSide = 25;
constexpr int kMostSide = 2000;

// GTK's own size with this name, for gtk_paper_size_free(), or null. gtk_paper_size_new() gives the
// usual paper for a name it does not know.
GtkPaperSize* known_paper(const std::string& name) {
    GtkPaperSize* found = nullptr;
    GList* sizes = gtk_paper_size_get_paper_sizes(FALSE);
    for (GList* at = sizes; at != nullptr && found == nullptr; at = at->next) {
        auto* size = static_cast<GtkPaperSize*>(at->data);
        if (name == gtk_paper_size_get_name(size)) {
            found = gtk_paper_size_copy(size);
        }
    }
    g_list_free_full(sizes,
                     [](gpointer size) { gtk_paper_size_free(static_cast<GtkPaperSize*>(size)); });
    return found;
}

} // namespace

std::string PrintSetup::default_path() {
    return gtkx::take_string(
        g_build_filename(g_get_user_config_dir(), program().folder.c_str(), "print.ini", nullptr));
}

PrintSetup::PrintSetup(const std::string& path) : file_(path) {
    file_.load();
    options_.colours = file_.get_bool(kPageGroup, kColours, options_.colours);
    options_.line_numbers = file_.get_bool(kPageGroup, kLineNumbers, options_.line_numbers);
    options_.header = file_.get_bool(kPageGroup, kHeader, options_.header);
}

void PrintSetup::set_options(const PrintOptions& options) {
    if (options == options_) {
        return;
    }
    options_ = options;
    file_.set_bool(kPageGroup, kColours, options.colours);
    file_.set_bool(kPageGroup, kLineNumbers, options.line_numbers);
    file_.set_bool(kPageGroup, kHeader, options.header);
}

gtkx::ObjectPtr<GtkPrintSettings> PrintSetup::settings() const {
    auto settings = gtkx::ObjectPtr<GtkPrintSettings>::adopt(gtk_print_settings_new());
    for (const char* key : kKept) {
        const std::string value = file_.get_string(kPrinterGroup, key, "");
        if (!value.empty()) {
            gtk_print_settings_set(settings.get(), key, value.c_str());
        }
    }
    return settings;
}

gtkx::ObjectPtr<GtkPageSetup> PrintSetup::page_setup() const {
    auto setup = gtkx::ObjectPtr<GtkPageSetup>::adopt(gtk_page_setup_new());
    const std::string name = file_.get_string(kPaperGroup, kPaperName, "");
    const int width = file_.get_int(kPaperGroup, kPaperWidth, 0);
    const int height = file_.get_int(kPaperGroup, kPaperHeight, 0);
    if (!name.empty() && width >= kLeastSide && width <= kMostSide && height >= kLeastSide &&
        height <= kMostSide) {
        GtkPaperSize* paper = known_paper(name);
        if (paper == nullptr) {
            paper =
                gtk_paper_size_new_custom(name.c_str(), name.c_str(), width, height, GTK_UNIT_MM);
        }
        gtk_page_setup_set_paper_size_and_default_margins(setup.get(), paper); // copies
        gtk_paper_size_free(paper);
    }
    gtk_page_setup_set_orientation(setup.get(), file_.get_bool(kPaperGroup, kLandscape, false)
                                                    ? GTK_PAGE_ORIENTATION_LANDSCAPE
                                                    : GTK_PAGE_ORIENTATION_PORTRAIT);
    return setup;
}

void PrintSetup::take(GtkPrintSettings* settings, GtkPageSetup* page_setup) {
    if (settings != nullptr) {
        for (const char* key : kKept) {
            const std::string value = gtkx::from_utf8(gtk_print_settings_get(settings, key));
            if (value != file_.get_string(kPrinterGroup, key, "")) {
                file_.set_string(kPrinterGroup, key, value);
            }
        }
    }
    if (page_setup != nullptr) {
        const GtkPaperSize* paper = gtk_page_setup_get_paper_size(page_setup); // borrowed
        GtkPaperSize* size = const_cast<GtkPaperSize*>(paper);
        const std::string name = gtk_paper_size_get_name(size);
        const int width = static_cast<int>(gtk_paper_size_get_width(size, GTK_UNIT_MM) + 0.5);
        const int height = static_cast<int>(gtk_paper_size_get_height(size, GTK_UNIT_MM) + 0.5);
        const GtkPageOrientation orientation = gtk_page_setup_get_orientation(page_setup);
        file_.set_string(kPaperGroup, kPaperName, name);
        file_.set_int(kPaperGroup, kPaperWidth, width);
        file_.set_int(kPaperGroup, kPaperHeight, height);
        file_.set_bool(kPaperGroup, kLandscape,
                       orientation == GTK_PAGE_ORIENTATION_LANDSCAPE ||
                           orientation == GTK_PAGE_ORIENTATION_REVERSE_LANDSCAPE);
    }
}

void PrintSetup::save() {
    const Status saved = file_.save();
    if (!saved.is_ok()) {
        logging::warning("print.ini: " + saved.error().message);
    }
}

} // namespace vermilion::ui
