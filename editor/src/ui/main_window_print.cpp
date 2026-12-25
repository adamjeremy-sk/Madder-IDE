// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// MainWindow's printing: File > Print... and File > Print Preview.

#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "core/document_list.h"
#include "core/editor_look.h"
#include "core/editor_settings.h"
#include "core/print_messages.h"
#include "ui/editor_page.h"
#include "ui/main_window.h"
#include "ui/print_controller.h"
#include "ui/print_text.h"

namespace vermilion::ui {

void MainWindow::start_printing() {
    PrintController::Host host;
    host.window = window_;
    host.message = [this](const std::string& text) { status_.show_message(text); };
    host.error = [this](const std::string& message, const std::string& detail) {
        show_error(message, detail);
    };
    host.idle = [this](bool failed) {
        if (std::exchange(quit_after_print_, false) && !failed) {
            gtk_window_close(window_);
        }
    };
    printing_ = std::make_unique<PrintController>(std::move(host));
}

// The active document's text, name, font and tab width; nothing without a document, or while its
// file loads.
std::optional<PrintJob::Document> MainWindow::document_to_print() {
    EditorPage* page = tabs_.active_editor(); // borrowed
    const std::optional<DocumentId> active = list_.active();
    const DocumentRecord* record = active ? list_.find(*active) : nullptr;
    if (page == nullptr || record == nullptr || page->loading()) {
        return std::nullopt;
    }
    const EditorSettings settings = load_settings(settings_);
    PrintJob::Document document;
    document.text = std::make_shared<PrintText>(page->buffer());
    document.look.name = record->title;
    document.look.font = settings.font;
    document.look.tab_width = settings.tab_width;
    return document;
}

void MainWindow::print() {
    std::optional<PrintJob::Document> document = document_to_print();
    if (document) {
        printing_->print(std::move(*document));
    }
}

void MainWindow::print_preview() {
    std::optional<PrintJob::Document> document = document_to_print();
    if (document) {
        printing_->preview(std::move(*document));
    }
}

bool MainWindow::wait_for_print() {
    if (!printing_ || !printing_->sending() || quit_after_print_) {
        return false;
    }
    status_.show_message(closing_after_print_message(printing_->printing()));
    quit_after_print_ = true;
    return true;
}

} // namespace vermilion::ui
