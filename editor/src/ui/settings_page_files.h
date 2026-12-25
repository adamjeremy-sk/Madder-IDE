// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Files tab of the Settings window: the two questions that opening and reloading can ask, and
// what the main window shows at a start.

#pragma once

#include <gtk/gtk.h>

#include <vector>

#include "core/editor_settings.h"
#include "core/start_choice.h"
#include "ui/gtkx/signal.h"
#include "ui/settings_page.h"

namespace vermilion::ui {

// The fields start_choice (design of M2.7; it acts at the next start), long_line_limit,
// large_file_limit and confirm_large_reload of EditorSettings, in two columns (M2.8): the row
// "On start:" with a drop-down of "Blank page" and "Reopen last tabs"; the row "Long line limit:"
// with a number box for the length of a line, in characters, above which opening a file asks first
// (it runs from settings::kLongLineLimitMin to settings::kLongLineLimitMax), and "characters"; the
// row "Large file limit:" with a number box for the size of a file, in megabytes, above which
// opening it asks first (settings::kLargeFileLimitMin to settings::kLargeFileLimitMax), and "MB";
// then the check box "Ask before reloading files over 10 MB" alone on its row. Without `start_row`
// (a program that keeps no tabs, core/editor_program.h) the page has no "On start:" row, and
// store() leaves start_choice as it was, so Apply keeps [files] on_start as settings.ini holds it.
class FilesSettingsPage : public SettingsPage {
public:
    explicit FilesSettingsPage(bool start_row = true);

    GtkWidget* widget() const override { return grid_; }
    void store(EditorSettings& settings) const override;

    // Where each start choice stands in the drop-down: BlankPage 0, ReopenTabs 1.
    static unsigned start_choice_index(StartChoice choice);
    // The inverse; an index other than 1 gives BlankPage.
    static StartChoice start_choice_at(unsigned index);

    // The controls (borrowed), for the tests.
    GtkWidget* confirm_check() const { return confirm_; }
    GtkWidget* limit_spin() const { return limit_; }
    GtkWidget* large_spin() const { return large_; }
    GtkWidget* start_dropdown() const { return start_; } // null without the start row

protected:
    void show_settings(const EditorSettings& settings) override;

private:
    GtkWidget* grid_ = nullptr; // the widgets are borrowed; the page's widget owns them
    GtkWidget* confirm_ = nullptr;
    GtkWidget* limit_ = nullptr;
    GtkWidget* large_ = nullptr;
    GtkWidget* start_ = nullptr; // null without the start row
    std::vector<gtkx::SignalConnection> signals_;
};

} // namespace vermilion::ui
