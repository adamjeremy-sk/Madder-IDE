// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Printing for one main window: File > Print... and File > Print Preview.

#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <string>

#include "ui/glib_timer.h"
#include "ui/gtkx/signal.h"
#include "ui/print_job.h"
#include "ui/print_preview_window.h"
#include "ui/print_setup.h"

namespace vermilion::ui {

// One print and one preview at a time. The dialog's Preview button opens the preview, and the
// preview's Print... the dialog, for the same text. Main loop only.
class PrintController {
public:
    struct Host {
        GtkWindow* window = nullptr; // borrowed: the dialog and the preview are over it
        std::function<void(const std::string&)> message; // for the status bar
        std::function<void(const std::string& message, const std::string& detail)> error;
        // A print is over, well or not (`failed`), and nothing is on its way.
        std::function<void(bool failed)> idle;
    };

    explicit PrintController(Host host, const std::string& setup_path = PrintSetup::default_path());

    PrintController(const PrintController&) = delete;
    PrintController& operator=(const PrintController&) = delete;

    void print(PrintJob::Document document);
    void preview(PrintJob::Document document);

    // Pages are on their way: a program that ended now would leave a PDF file unfinished.
    bool sending() const { return job_ && job_->sending(); }
    // The name of the document being printed.
    const std::string& printing() const { return name_; }

    // The preview (borrowed), or null while it is closed; and the job, for a test.
    PrintPreviewWindow* preview_window() const { return preview_.get(); }
    PrintJob* job() const { return job_.get(); }

private:
    void start(PrintJob::Document document, GtkWindow* parent);
    void ended(const PrintJob::Outcome& outcome);
    void open_preview(PrintJob::Document document, const PrintPart& part);

    Host host_;
    PrintSetup setup_;
    std::string name_;
    PrintJob::Document document_; // the job's
    std::unique_ptr<PrintPreviewWindow> preview_;
    gtkx::SignalConnection preview_destroyed_;
    std::unique_ptr<PrintJob> job_; // after setup_ and preview_, which it uses
    GlibTimer after_;               // what follows a job, once the job's own call has returned
};

} // namespace vermilion::ui
