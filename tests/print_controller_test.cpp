// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of what a window does with its prints: one at a time, the preview, and what it says.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

#include "open_test_dir.h"
#include "print_test_util.h"
#include "ui/print_controller.h"

namespace {

using print_test::pump_until;
using vermilion::ui::PrintController;
using vermilion::ui::PrintJob;
using vermilion::ui::PrintText;

class PrintControllerTest : public open_test::OpenTestDir {
protected:
    void SetUp() override {
        if (!print_test::display()) {
            GTEST_SKIP() << "no display";
        }
        OpenTestDir::SetUp();
        window_ = GTK_WINDOW(gtk_window_new()); // destroyed in TearDown
        gtk_window_present(window_);
        PrintController::Host host;
        host.window = window_;
        host.message = [this](const std::string& text) { messages_.push_back(text); };
        host.error = [this](const std::string& text, const std::string&) {
            errors_.push_back(text);
        };
        host.idle = [this](bool failed) { idles_.push_back(failed); };
        controller_ = std::make_unique<PrintController>(host, path_of("print.ini"));
    }

    void TearDown() override {
        controller_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
        OpenTestDir::TearDown();
    }

    static PrintJob::Document document(const std::string& text) {
        const auto buffer = print_test::document(text);
        PrintJob::Document result;
        result.text = std::make_shared<PrintText>(buffer.get());
        result.look.name = "a.txt";
        return result;
    }

    void answer(int response) {
        GtkWindow* dialog = print_test::print_dialog();
        ASSERT_NE(dialog, nullptr);
        g_signal_emit_by_name(dialog, "response", response);
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<PrintController> controller_;
    std::vector<std::string> messages_;
    std::vector<std::string> errors_;
    std::vector<bool> idles_;
};

TEST_F(PrintControllerTest, ACancelledPrintSaysNothing) {
    controller_->print(document("one\n"));
    EXPECT_FALSE(controller_->sending());
    answer(GTK_RESPONSE_CANCEL);
    ASSERT_TRUE(pump_until([this] { return !idles_.empty(); }));
    EXPECT_EQ(controller_->job(), nullptr);
    EXPECT_EQ(controller_->preview_window(), nullptr);
    EXPECT_TRUE(messages_.empty());
    EXPECT_FALSE(idles_.front());
}

TEST_F(PrintControllerTest, OnePrintAtATime) {
    controller_->print(document("one\n"));
    controller_->print(document("two\n"));
    ASSERT_EQ(messages_.size(), 1U);
    EXPECT_EQ(messages_.front(), "\u201ca.txt\u201d is still being printed.");
    answer(GTK_RESPONSE_CANCEL);
    ASSERT_TRUE(pump_until([this] { return !idles_.empty(); }));
    controller_->print(document("two\n"));
    EXPECT_EQ(messages_.size(), 1U);
    answer(GTK_RESPONSE_CANCEL);
    ASSERT_TRUE(pump_until([this] { return idles_.size() == 2; }));
}

TEST_F(PrintControllerTest, TheDialogsPreviewOpensThePreview) {
    controller_->print(document("one\n"));
    answer(GTK_RESPONSE_APPLY);
    ASSERT_TRUE(pump_until([this] { return controller_->preview_window() != nullptr; }));
    ASSERT_TRUE(pump_until([this] { return controller_->preview_window()->pages() == 1; }));
    EXPECT_EQ(controller_->job(), nullptr);
}

TEST_F(PrintControllerTest, ASecondPreviewTakesTheSameWindow) {
    controller_->preview(document("one\n"));
    GtkWindow* first = controller_->preview_window()->window();
    controller_->preview(document(print_test::lines(300)));
    EXPECT_EQ(controller_->preview_window()->window(), first);
    ASSERT_TRUE(pump_until([this] { return controller_->preview_window()->pages() > 1; }));
    gtk_window_destroy(first);
    EXPECT_EQ(controller_->preview_window(), nullptr);
    controller_->preview(document("one\n"));
    EXPECT_NE(controller_->preview_window(), nullptr);
}

// The main window goes with its preview and its dialog open.
TEST_F(PrintControllerTest, EverythingGoesWithTheWindow) {
    controller_->preview(document("one\n"));
    controller_->print(document("one\n"));
    pump_until([] { return false; }, 1);
    gtk_window_destroy(window_);
    window_ = nullptr;
    EXPECT_EQ(controller_->preview_window(), nullptr);
    controller_.reset();
    EXPECT_TRUE(
        pump_until([] { return g_list_model_get_n_items(gtk_window_get_toplevels()) == 0; }));
    EXPECT_TRUE(errors_.empty());
}

} // namespace
