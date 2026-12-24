// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of one print from its dialog to its end: a PDF file, the dialog's Preview and Cancel, and
// what goes wrong. On a real display.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>

#include "open_test_dir.h"
#include "print_test_util.h"
#include "ui/gtkx/string.h"
#include "ui/print_job.h"
#include "ui/print_setup.h"

namespace {

using print_test::pump_until;
using vermilion::ui::PrintJob;
using vermilion::ui::PrintSetup;
using vermilion::ui::PrintText;

class PrintJobTest : public open_test::OpenTestDir {
protected:
    void SetUp() override {
        if (!print_test::display()) {
            GTEST_SKIP() << "no display";
        }
        OpenTestDir::SetUp();
        setup_ = std::make_unique<PrintSetup>(path_of("print.ini"));
    }

    void make(const std::string& text, const char* language = "", int begin = 0, int end = 0) {
        const auto buffer = print_test::document(text, language);
        print_test::select(buffer.get(), begin, end);
        PrintJob::Document document;
        document.text = std::make_shared<PrintText>(buffer.get());
        document.look.name = "two words.tar.gz";
        job_ = std::make_unique<PrintJob>(std::move(document), *setup_,
                                          [this](const PrintJob::Outcome& outcome) {
                                              ++ends_;
                                              outcome_ = outcome;
                                              at_end_ = pdf();
                                          });
    }

    // Prints to the file `name` in the test's folder, through the dialog.
    void print_to_file(const std::string& name = "out.pdf",
                       GtkPrintPages pages = GTK_PRINT_PAGES_ALL) {
        const auto settings = setup_->settings();
        gtk_print_settings_set_printer(settings.get(), "Print to File");
        gtk_print_settings_set_print_pages(settings.get(), pages);
        const std::string uri = vermilion::gtkx::take_string(
            g_filename_to_uri(path_of(name).c_str(), nullptr, nullptr));
        gtk_print_settings_set(settings.get(), GTK_PRINT_SETTINGS_OUTPUT_URI, uri.c_str());
        gtk_print_operation_set_print_settings(job_->operation(), settings.get());
        job_->start(nullptr);
        GtkWindow* dialog = print_test::print_dialog();
        ASSERT_NE(dialog, nullptr);
        ASSERT_TRUE(print_test::press_print(dialog));
    }

    std::string pdf() const {
        std::ostringstream text;
        text << std::ifstream(path_of("out.pdf"), std::ios::binary).rdbuf();
        return text.str();
    }

    std::unique_ptr<PrintSetup> setup_;
    std::unique_ptr<PrintJob> job_;
    int ends_ = 0;
    std::optional<PrintJob::Outcome> outcome_;
    std::string at_end_; // the file as it was when the end was told
};

TEST_F(PrintJobTest, AFileIsWholeWhenItsEndIsTold) {
    make(print_test::lines(400));
    EXPECT_FALSE(job_->sending());
    print_to_file();
    ASSERT_TRUE(pump_until([this] { return ends_ > 0; }));
    EXPECT_EQ(outcome_->end, PrintJob::End::Written) << outcome_->detail;
    EXPECT_EQ(outcome_->detail, path_of("out.pdf"));
    EXPECT_GT(outcome_->pages, 4U);
    EXPECT_TRUE(job_->sending());
    ASSERT_GT(at_end_.size(), 1000U);
    EXPECT_EQ(at_end_.substr(0, 5), "%PDF-");
    EXPECT_NE(at_end_.find("%%EOF", at_end_.size() - 10), std::string::npos);
    job_.reset();
    pump_until([] { return false; }, 1);
    EXPECT_EQ(ends_, 1);
}

TEST_F(PrintJobTest, TheSelectionAlone) {
    const std::string text = print_test::lines(1000);
    make(text, "", 0, static_cast<int>(text.find("line 11\n")));
    print_to_file("out.pdf", GTK_PRINT_PAGES_SELECTION);
    ASSERT_TRUE(pump_until([this] { return ends_ > 0; }));
    EXPECT_EQ(outcome_->end, PrintJob::End::Written);
    EXPECT_EQ(outcome_->pages, 1U);
    EXPECT_EQ(outcome_->part.lines(), 10U);
}

TEST_F(PrintJobTest, AFileThatCannotBeWrittenIsAFailureWithItsReason) {
    make("one\n");
    print_to_file(std::string(300, 'x') + ".pdf"); // longer than a file's name can be
    ASSERT_TRUE(pump_until([this] { return ends_ > 0; }));
    EXPECT_EQ(outcome_->end, PrintJob::End::Failed);
    EXPECT_FALSE(outcome_->detail.empty());
}

TEST_F(PrintJobTest, DestroyedInTheMiddleItTellsNothing) {
    make(print_test::lines(60000), "");
    print_to_file();
    ASSERT_TRUE(pump_until([this] { return job_->sending(); }));
    job_.reset();
    pump_until([] { return false; }, 1);
    EXPECT_EQ(ends_, 0);
}

TEST_F(PrintJobTest, CancelInTheDialogEndsIt) {
    make("one\n");
    job_->start(nullptr);
    GtkWindow* window = print_test::print_dialog();
    ASSERT_NE(window, nullptr);
    EXPECT_FALSE(job_->sending());
    g_signal_emit_by_name(window, "response", GTK_RESPONSE_CANCEL);
    ASSERT_TRUE(pump_until([this] { return ends_ > 0; }));
    EXPECT_EQ(outcome_->end, PrintJob::End::Cancelled);
    EXPECT_FALSE(open_test::fs::exists(path_of("print.ini")));
}

TEST_F(PrintJobTest, ThePreviewIsOursAndNoFileIsWritten) {
    make("one\n");
    job_->start(nullptr);
    GtkWindow* window = print_test::print_dialog();
    ASSERT_NE(window, nullptr);
    g_signal_emit_by_name(window, "response", GTK_RESPONSE_APPLY);
    ASSERT_TRUE(pump_until([this] { return ends_ > 0; }));
    EXPECT_EQ(outcome_->end, PrintJob::End::Previewed);
    EXPECT_FALSE(job_->sending());
    EXPECT_EQ(outcome_->part.lines(), 1U);
}

TEST_F(PrintJobTest, DestroyedWithItsDialogOpenItTakesItDown) {
    make("one\n");
    job_->start(nullptr);
    ASSERT_NE(print_test::print_dialog(), nullptr);
    job_.reset();
    EXPECT_TRUE(
        pump_until([] { return g_list_model_get_n_items(gtk_window_get_toplevels()) == 0; }));
    EXPECT_EQ(ends_, 0);
}

} // namespace
