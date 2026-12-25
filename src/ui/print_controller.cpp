// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The print dialog, the preview and what the status bar says of them.

#include "ui/print_controller.h"

#include <memory>
#include <string>
#include <utility>

#include "core/print_messages.h"

namespace vermilion::ui {

PrintController::PrintController(Host host, const std::string& setup_path)
    : host_(std::move(host)), setup_(setup_path) {}

void PrintController::print(PrintJob::Document document) {
    start(std::move(document), host_.window);
}

void PrintController::preview(PrintJob::Document document) {
    const PrintPart all = document.text->all();
    open_preview(std::move(document), all);
}

void PrintController::start(PrintJob::Document document, GtkWindow* parent) {
    if (job_) { // the dialog, which is modal, or pages on their way
        host_.message(still_printing_message(name_));
        return;
    }
    name_ = document.look.name;
    document_ = document;
    job_ = std::make_unique<PrintJob>(std::move(document), setup_,
                                      [this](const PrintJob::Outcome& outcome) { ended(outcome); });
    job_->start(parent);
}

// The job calls this from inside one of GTK's signals, so it is destroyed a moment later.
void PrintController::ended(const PrintJob::Outcome& outcome) {
    switch (outcome.end) {
    case PrintJob::End::Printed:
        host_.message(printed_message(name_, outcome.pages));
        break;
    case PrintJob::End::Written:
        host_.message(printed_to_file_message(name_, outcome.detail, outcome.pages));
        break;
    case PrintJob::End::Failed:
        host_.error(print_failed_message(name_), outcome.detail);
        break;
    case PrintJob::End::Previewed:
    case PrintJob::End::Cancelled:
        break;
    }
    after_.start(0, [this, failed = outcome.end == PrintJob::End::Failed,
                     previewed = outcome.end == PrintJob::End::Previewed, part = outcome.part] {
        job_.reset();
        const PrintJob::Document document = std::move(document_);
        document_ = PrintJob::Document{};
        if (previewed) {
            open_preview(document, part);
        } else if (preview_) {
            preview_->refresh(); // the dialog may have changed the paper or the ticks
        }
        if (host_.idle) {
            host_.idle(failed);
        }
    });
}

void PrintController::open_preview(PrintJob::Document document, const PrintPart& part) {
    if (!preview_) {
        preview_ = std::make_unique<PrintPreviewWindow>(
            host_.window, setup_, [this] { start(preview_->document(), preview_->window()); });
        preview_destroyed_ = gtkx::connect<void(GtkWidget*)>(
            preview_->window(), "destroy", [this](GtkWidget*) { preview_.reset(); });
    }
    preview_->show(std::move(document), part);
}

} // namespace vermilion::ui
