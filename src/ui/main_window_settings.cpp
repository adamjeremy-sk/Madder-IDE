// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// MainWindow::open_settings: the Settings window, and what Apply does to the program.

#include <memory>
#include <optional>
#include <utility>

#include "core/editor_program.h"
#include "core/editor_settings.h"
#include "core/external_messages.h"
#include "core/result.h"
#include "core/settings_io.h"
#include "core/translate.h"
#include "core/window_size.h"
#include "ui/gtkx/signal.h"
#include "ui/main_window.h"
#include "ui/settings_page_appearance.h"
#include "ui/settings_page_editor.h"
#include "ui/settings_page_files.h"
#include "ui/settings_window.h"

namespace vermilion::ui {

void MainWindow::open_settings() {
    if (!settings_window_) {
        SettingsWindow::Host host;
        // Read settings.ini again at every open, so a change made by another program shows.
        host.current = [this] { return reread_settings(settings_); };
        // The size the window would have un-maximized (GTK keeps the default size up to date when
        // the person resizes the window), or nothing while it is maximized.
        host.window_size = [this]() -> std::optional<WindowSize> {
            if (gtk_window_is_maximized(window_) != FALSE) {
                return std::nullopt;
            }
            int width = 0;
            int height = 0;
            gtk_window_get_default_size(window_, &width, &height);
            if (width <= 0 || height <= 0) {
                return std::nullopt;
            }
            return WindowSize{width, height};
        };
        // The file first, then the look.
        host.apply = [this](const EditorSettings& chosen) {
            const bool other_language = load_settings(settings_).language != chosen.language;
            const Status saved = save_settings(chosen, settings_);
            if (!saved.is_ok()) {
                status_.show_message(settings_save_failed_message(saved.error().message));
            } else if (other_language) {
                status_.show_message(fill(tr("The language changes when {program} starts again."),
                                          {{"program", program().short_name}}));
            }
            if (appearance_ != nullptr) {
                appearance_->apply(chosen);
            }
            apply_spelling(chosen);
            update_state();
        };
        // The focus goes back to the text.
        host.closed = [this] { focus_active_view(); };
        settings_window_ = std::make_unique<SettingsWindow>(window_, std::move(host));
        settings_window_->add_page(tr("Appearance"), std::make_unique<AppearancePage>());
        settings_window_->add_page(tr("Editor"),
                                   std::make_unique<EditorSettingsPage>(spell_.languages()));
        settings_window_->add_page(tr("Files"),
                                   std::make_unique<FilesSettingsPage>(program().keeps_tabs));
        settings_window_destroy_ =
            gtkx::connect<void(GtkWidget*)>(GTK_WIDGET(settings_window_->window()), "destroy",
                                            [this](GtkWidget*) { settings_window_.reset(); });
    }
    settings_window_->open();
}

} // namespace vermilion::ui
