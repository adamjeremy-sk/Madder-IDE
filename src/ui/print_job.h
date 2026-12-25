// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One print: the dialog, the pages and what came of it.

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/translate.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"
#include "ui/print_layout.h"
#include "ui/print_setup.h"
#include "ui/print_text.h"

namespace vermilion::ui {

// The ticks, in the dialog and in the preview.
inline constexpr const char* kPrintColoursLabel = tr_later("_Colours");
inline constexpr const char* kPrintNumbersLabel = tr_later("_Line numbers");
inline constexpr const char* kPrintHeaderLabel = tr_later("_Header with the name and the page");

// The paper of a page setup with the white edges, at the person's scale in percent.
PrintPaper paper_of(GtkPageSetup* page_setup, double scale_percent);

// Shows GTK's print dialog with a tab of our own ("Text": the ticks of PrintOptions), then
// prints, or writes a PDF file, page by page while the program goes on. Main loop only.
class PrintJob {
public:
    // What is printed. `look.options` is not used: PrintSetup has the options.
    struct Document {
        std::shared_ptr<PrintText> text;
        PrintLook look;
    };

    enum class End {
        Printed,   // given to the printer
        Written,   // a file; `detail` is its path
        Previewed, // the dialog's Preview was pressed
        Cancelled,
        Failed, // `detail` is the reason
    };
    struct Outcome {
        End end = End::Cancelled;
        std::size_t pages = 0;
        std::string detail;
        PrintPart part; // what the person chose to print: all, or the selection
    };

    // `setup` is borrowed; it takes what the dialog was left with, and is saved, when the person
    // prints or asks for the preview. `ended` is called once, from the main loop, when the printer
    // has all of the text or the file is written, and may destroy this object: before that, a file
    // would stay empty.
    PrintJob(Document document, PrintSetup& setup, std::function<void(const Outcome&)> ended);

    // Takes the dialog down, or stops the printing, without a call of `ended`.
    ~PrintJob();

    PrintJob(const PrintJob&) = delete;
    PrintJob& operator=(const PrintJob&) = delete;

    // Begins, over `parent` (borrowed, may be null). Call it once. A test gives another action
    // than the dialog.
    void start(GtkWindow* parent,
               GtkPrintOperationAction action = GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG);

    // The dialog has been answered with Print, and the printer or the file has not everything yet.
    bool sending() const { return layout_ != nullptr; }

    // GTK's operation (borrowed), for a test.
    GtkPrintOperation* operation() const { return operation_.get(); }

private:
    void connect_signals();
    GtkWidget* build_options();
    void read_options();
    void begin(GtkPrintContext* context);
    bool paginate();
    bool preview(GtkPrintOperationPreview* preview, GtkPrintContext* context);
    void done(GtkPrintOperationResult result);
    void look_at_status();
    void finish(Outcome outcome);

    Document document_;
    PrintSetup& setup_; // borrowed
    std::function<void(const Outcome&)> ended_;
    gtkx::ObjectPtr<GtkPrintOperation> operation_;
    std::vector<gtkx::SignalConnection> signals_;
    PrintPart part_;
    std::unique_ptr<PrintLayout> layout_;
    GtkWidget* options_ = nullptr; // the dialog's tab with the ticks; null when the dialog is gone
    GtkWidget* colours_ = nullptr; // the ticks, borrowed: alive while the dialog is
    GtkWidget* numbers_ = nullptr;
    GtkWidget* header_ = nullptr;
    bool previewing_ = false;
    // Every page is drawn, and this is told once the printer or the file has them.
    std::optional<Outcome> on_its_way_;
};

} // namespace vermilion::ui
