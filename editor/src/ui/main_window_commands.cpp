// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The main window's commands from its menus and keys: files, editing, tabs, the encoding and line
// endings, About and Help.

#include "ui/main_window.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "core/editor_program.h"
#include "core/log.h"
#include "core/print_pages.h"
#include "core/translate.h"
#include "core/version.h"
#include "ui/editor_page.h"
#include "ui/window_title.h"

namespace vermilion::ui {

void MainWindow::new_file() {
    tabs_.add_untitled();
}

void MainWindow::open_file() {
    opener_.choose();
}

void MainWindow::save() {
    std::optional<DocumentId> active = list_.active();
    if (active) {
        saves_.save(*active);
    }
}

void MainWindow::save_as() {
    std::optional<DocumentId> active = list_.active();
    if (active) {
        saves_.save_as(*active);
    }
}

void MainWindow::close_active() {
    std::optional<DocumentId> active = list_.active();
    if (active) {
        close_document(*active);
    }
}

void MainWindow::close_document(DocumentId id) {
    end_replace_job();
    saves_.request_close(id);
}

// Goes through "close-request", so unsaved changes are asked about the same way as the
// window's own close button.
void MainWindow::quit() {
    gtk_window_close(window_);
}

// An open menu holds the keyboard focus, so the command goes to the active editor, not to the
// focused widget.
void MainWindow::edit(const char* widget_action) {
    EditorPage* editor = tabs_.active_editor(); // borrowed
    if (editor == nullptr) {
        return;
    }
    const std::string action(widget_action);
    const bool timed = action == "text.undo" || action == "text.redo";
    const std::int64_t begin = g_get_monotonic_time();
    gtk_widget_activate_action(editor->view(), widget_action, nullptr);
    if (timed) {
        // Undo and Redo of a big Replace All are one call that blocks the window: the log shows how
        // long (G_MESSAGES_DEBUG=vermilion).
        logging::debug("edit: action=" + action +
                       " ms=" + std::to_string((g_get_monotonic_time() - begin) / 1000) +
                       " characters=" + std::to_string(editor->char_count()));
    }
}

void MainWindow::move_line(bool down) {
    EditorPage* editor = tabs_.active_editor(); // borrowed
    if (editor != nullptr) {
        editor->move_lines(down);
    }
}

void MainWindow::insert_page_break() {
    EditorPage* editor = tabs_.active_editor(); // borrowed
    if (editor != nullptr) {
        editor->insert(std::string(1, kPageBreak));
    }
}

void MainWindow::next_tab() {
    tabs_.select_next();
}

void MainWindow::previous_tab() {
    tabs_.select_previous();
}

void MainWindow::set_word_wrap(bool wrap) {
    EditorPage* editor = tabs_.active_editor(); // borrowed
    if (editor != nullptr) {
        editor->set_wrap(wrap);
    }
}

void MainWindow::reopen_as(const std::string& encoding_id) {
    std::optional<DocumentId> active = list_.active();
    if (active) {
        formats_.reopen_as(*active, encoding_id);
    }
}

// File > Reload from Disk (Ctrl+R). The controller asks first when the document has unsaved
// changes, or when its file is large and the setting asks for it; it does nothing for a document
// without a file.
void MainWindow::reload_from_disk() {
    std::optional<DocumentId> active = list_.active();
    if (active && external_) {
        external_->reload_from_disk(*active);
    }
}

void MainWindow::save_with_encoding(const std::string& encoding_id) {
    std::optional<DocumentId> active = list_.active();
    if (active) {
        formats_.save_with_encoding(*active, encoding_id);
    }
}

void MainWindow::set_line_ending(const std::string& line_ending_id) {
    std::optional<DocumentId> active = list_.active();
    if (active) {
        formats_.set_line_ending(*active, line_ending_id);
    }
}

void MainWindow::about() {
    // The icon is named after the application ID (borrowed strings).
    GtkApplication* app = gtk_window_get_application(window_);
    const char* icon = g_application_get_application_id(G_APPLICATION(app));
    gtk_show_about_dialog(window_, "program-name", shown_name(), "logo-icon-name", icon, "version",
                          program_version().c_str(), "comments",
                          tr("A native Linux text and code editor."), "copyright",
                          "Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)", "license-type",
                          GTK_LICENSE_GPL_3_0, "website", program().website.c_str(), nullptr);
}

// One help window at a time: a second Help > Index brings the open one forward. The window is
// destroyed by GTK (its close button, or with this window); the C++ side goes with it.
void MainWindow::show_help() {
    if (help_) {
        help_->present();
        return;
    }
    // A manual that the warm-up has not read yet is read now (a few milliseconds), so the window
    // opens with its pages and Contents.
    manual_.load_now();
    GtkApplication* app = gtk_window_get_application(window_); // borrowed
    help_ = std::make_unique<HelpWindow>(app, window_, manual_);
    help_destroy_ = gtkx::connect<void(GtkWidget*)>(GTK_WIDGET(help_->window()), "destroy",
                                                    [this](GtkWidget*) { help_.reset(); });
    help_->present();
}

} // namespace vermilion::ui
