// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What Vermilion remembers for the next print: the three ticks, the paper and the printer.

#pragma once

#include <gtk/gtk.h>

#include <string>

#include "core/print_options.h"
#include "core/settings_file.h"
#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

// Kept in print.ini beside settings.ini. Of what the print dialog asks, only what stays the same
// from one print to the next is kept: the paper and its orientation, the printer, both sides,
// colour and quality. The copies, the pages and the name of a PDF file belong to one print. Main
// loop only.
class PrintSetup {
public:
    // Reads the file at `path`; a missing or a bad one gives the defaults: the ticks of
    // PrintOptions and the paper of the person's country, upright.
    explicit PrintSetup(const std::string& path = default_path());

    PrintSetup(const PrintSetup&) = delete;
    PrintSetup& operator=(const PrintSetup&) = delete;

    // $XDG_CONFIG_HOME/vermilion/print.ini.
    static std::string default_path();

    const PrintOptions& options() const { return options_; }
    void set_options(const PrintOptions& options);

    // Settings and a page setup of their own for one print (full references), as remembered.
    gtkx::ObjectPtr<GtkPrintSettings> settings() const;
    gtkx::ObjectPtr<GtkPageSetup> page_setup() const;

    // Remembers what the dialog was left with. Both are borrowed; null changes nothing.
    void take(GtkPrintSettings* settings, GtkPageSetup* page_setup);

    // Writes the file when something has changed. A failure is logged; the choice still holds
    // until the program ends.
    void save();

private:
    SettingsFile file_;
    PrintOptions options_;
};

} // namespace vermilion::ui
