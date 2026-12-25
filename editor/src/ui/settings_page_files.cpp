// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Files tab: lays out its drop-down, number boxes and check box and maps them to the settings.

#include "ui/settings_page_files.h"

#include <cstdint>

#include "core/settings_keys.h"
#include "core/translate.h"
#include "ui/settings_page_layout.h"

namespace vermilion::ui {
namespace {

constexpr double kLimitStep = 10000.0;
constexpr double kLimitPageStep = 100000.0;
constexpr double kLargeStep = 10.0;
constexpr double kLargePageStep = 100.0;

} // namespace

unsigned FilesSettingsPage::start_choice_index(StartChoice choice) {
    switch (choice) {
    case StartChoice::BlankPage:
        return 0;
    case StartChoice::ReopenTabs:
        return 1;
    }
    return 0;
}

StartChoice FilesSettingsPage::start_choice_at(unsigned index) {
    return index == 1 ? StartChoice::ReopenTabs : StartChoice::BlankPage;
}

FilesSettingsPage::FilesSettingsPage(bool start_row) {
    grid_ = settings_grid(); // floating; the window's notebook takes it over

    if (start_row) {
        const char* const starts[] = {tr("Blank page"), tr("Reopen last tabs"), nullptr};
        start_ = gtk_drop_down_new_from_strings(starts); // floating; the grid takes it over
        add_row(GTK_GRID(grid_), settings_label(tr("On _start:"), start_), start_);
    }

    limit_ = gtk_spin_button_new_with_range(settings::kLongLineLimitMin,
                                            settings::kLongLineLimitMax, kLimitStep); // floating
    gtk_spin_button_set_increments(GTK_SPIN_BUTTON(limit_), kLimitStep, kLimitPageStep);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(limit_), TRUE);
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, kSettingsSpacing); // floating
    gtk_box_append(GTK_BOX(box), limit_);                          // the box takes it over
    gtk_box_append(GTK_BOX(box), gtk_label_new(tr("characters"))); // the box takes it over
    add_row(GTK_GRID(grid_), settings_label(tr("Long _line limit:"), limit_), box);

    large_ = gtk_spin_button_new_with_range(settings::kLargeFileLimitMin,
                                            settings::kLargeFileLimitMax, kLargeStep); // floating
    gtk_spin_button_set_increments(GTK_SPIN_BUTTON(large_), kLargeStep, kLargePageStep);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(large_), TRUE);
    GtkWidget* large_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, kSettingsSpacing); // floating
    gtk_box_append(GTK_BOX(large_box), large_);                  // the box takes it over
    gtk_box_append(GTK_BOX(large_box), gtk_label_new(tr("MB"))); // the box takes it over
    add_row(GTK_GRID(grid_), settings_label(tr("Large _file limit:"), large_), large_box);

    confirm_ = gtk_check_button_new_with_mnemonic(
        tr("Ask before _reloading files over 10 MB")); // floating
    settings_grid_wide_row(GTK_GRID(grid_), confirm_);

    signals_.push_back(gtkx::connect<void(GtkCheckButton*)>(
        confirm_, "toggled", [this](GtkCheckButton*) { notify_changed(); }));
    signals_.push_back(gtkx::connect<void(GtkSpinButton*)>(
        limit_, "value-changed", [this](GtkSpinButton*) { notify_changed(); }));
    signals_.push_back(gtkx::connect<void(GtkSpinButton*)>(
        large_, "value-changed", [this](GtkSpinButton*) { notify_changed(); }));
    if (start_ != nullptr) {
        signals_.push_back(gtkx::connect<void(GObject*, GParamSpec*)>(
            start_, "notify::selected", [this](GObject*, GParamSpec*) { notify_changed(); }));
    }
}

void FilesSettingsPage::show_settings(const EditorSettings& settings) {
    gtk_check_button_set_active(GTK_CHECK_BUTTON(confirm_), settings.confirm_large_reload);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(limit_),
                              static_cast<double>(settings.long_line_limit));
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(large_),
                              static_cast<double>(settings.large_file_limit));
    if (start_ != nullptr) {
        gtk_drop_down_set_selected(GTK_DROP_DOWN(start_),
                                   start_choice_index(settings.start_choice));
    }
}

void FilesSettingsPage::store(EditorSettings& settings) const {
    settings.confirm_large_reload =
        gtk_check_button_get_active(GTK_CHECK_BUTTON(confirm_)) != FALSE;
    settings.long_line_limit =
        static_cast<std::uint64_t>(gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(limit_)));
    settings.large_file_limit =
        static_cast<std::uint64_t>(gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(large_)));
    if (start_ != nullptr) {
        settings.start_choice = start_choice_at(gtk_drop_down_get_selected(GTK_DROP_DOWN(start_)));
    }
}

} // namespace vermilion::ui
