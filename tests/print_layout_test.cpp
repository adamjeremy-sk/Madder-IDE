// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the pages of a document: where they begin and what is drawn on them.

#include <gtest/gtest.h>
#include <gtksourceview/gtksource.h>

#include <memory>
#include <string>

#include "print_test_util.h"
#include "ui/print_layout.h"
#include "ui/print_text.h"

namespace {

using print_test::a4;
using print_test::document;
using print_test::lines;
using print_test::ObjectPtr;
using print_test::Sheet;
using vermilion::PrintOptions;
using vermilion::PrintPaper;
using vermilion::ui::print_context;
using vermilion::ui::PrintLayout;
using vermilion::ui::PrintLook;
using vermilion::ui::PrintText;

class PrintLayoutTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (!print_test::display()) {
            GTEST_SKIP() << "no display";
        }
        look_.name = "forecast.cpp";
    }

    void lay_out(const std::string& text, const char* language = "", bool selection = false) {
        const auto buffer = document(text, language);
        if (selection) {
            print_test::select(buffer.get(), select_begin_, select_end_);
        }
        text_ = std::make_unique<PrintText>(buffer.get());
        layout_ = std::make_unique<PrintLayout>(
            *text_, selection ? text_->selection() : text_->all(), look_, paper_, print_context());
        while (!layout_->step()) {
        }
    }

    int top() const { return static_cast<int>(paper_.top); }
    int left() const { return static_cast<int>(paper_.left); }
    int right() const { return static_cast<int>(paper_.width - paper_.right); }
    int bottom() const { return static_cast<int>(paper_.height - paper_.bottom); }

    PrintLook look_;
    PrintPaper paper_ = a4();
    std::unique_ptr<PrintText> text_;
    std::unique_ptr<PrintLayout> layout_;
    int select_begin_ = 0;
    int select_end_ = 0;
};

TEST_F(PrintLayoutTest, AnEmptyDocumentIsOnePageWithItsHeader) {
    lay_out("");
    ASSERT_EQ(layout_->pages(), 1U);
    EXPECT_DOUBLE_EQ(layout_->progress(), 1.0);
    const Sheet sheet(*layout_, 0, paper_);
    EXPECT_GT(sheet.ink(), 0);
    EXPECT_EQ(sheet.ink(0, top() + 30, sheet.width(), sheet.height()), 0);
}

TEST_F(PrintLayoutTest, NothingIsDrawnOnTheMargins) {
    look_.options.line_numbers = true;
    std::string text;
    for (int i = 0; i < 300; ++i) {
        text += std::string(200, 'W') + " words " + std::to_string(i) + "\n";
    }
    lay_out(text);
    ASSERT_GT(layout_->pages(), 5U);
    for (const std::size_t page : {std::size_t{0}, layout_->pages() - 1}) {
        const Sheet sheet(*layout_, page, paper_);
        EXPECT_GT(sheet.ink(), 100);
        EXPECT_EQ(sheet.ink(0, 0, sheet.width(), top() - 1), 0);
        EXPECT_EQ(sheet.ink(0, bottom() + 1, sheet.width(), sheet.height()), 0);
        EXPECT_EQ(sheet.ink(0, 0, left() - 1, sheet.height()), 0);
        EXPECT_EQ(sheet.ink(right() + 1, 0, sheet.width(), sheet.height()), 0);
    }
}

TEST_F(PrintLayoutTest, EveryLineIsOnOnePageOnly) {
    look_.options.header = false;
    lay_out(lines(500));
    const std::size_t pages = layout_->pages();
    ASSERT_GT(pages, 3U);
    // A page more of the same height for as many lines more.
    lay_out(lines(1000));
    EXPECT_NEAR(static_cast<double>(layout_->pages()), 2.0 * static_cast<double>(pages), 1.0);
}

TEST_F(PrintLayoutTest, APageBreakBeginsAPage) {
    lay_out("one\n\f\ntwo\n");
    EXPECT_EQ(layout_->pages(), 2U);
    lay_out("one\ftwo\fthree\n");
    EXPECT_EQ(layout_->pages(), 3U);
    lay_out("\f\f\fone\n\f\f\n");
    EXPECT_EQ(layout_->pages(), 1U);
}

TEST_F(PrintLayoutTest, TheTicksChangeWhatIsDrawn) {
    const std::string text = "// a comment\nint a = 1;\nreturn a;\n";
    lay_out(text, "cpp");
    {
        const Sheet sheet(*layout_, 0, paper_);
        EXPECT_GT(sheet.ink(true), 20);
        EXPECT_GT(sheet.ink(0, top(), sheet.width(), top() + 12), 0);
    }
    look_.options = PrintOptions{};
    look_.options.colours = false;
    look_.options.header = false;
    lay_out(text, "cpp");
    const Sheet plain(*layout_, 0, paper_);
    EXPECT_EQ(plain.ink(true), 0);
    look_.options.line_numbers = true;
    lay_out(text, "cpp");
    const Sheet numbered(*layout_, 0, paper_);
    EXPECT_GT(numbered.ink(), plain.ink());
}

// The numbers are the document's own, also for a selection further down.
TEST_F(PrintLayoutTest, ASelectionKeepsItsLineNumbers) {
    look_.options.line_numbers = true;
    look_.options.header = false;
    const std::string text = lines(300);
    select_begin_ = static_cast<int>(text.find("line 201"));
    select_end_ = static_cast<int>(text.find("line 203"));
    lay_out(text, "", true);
    ASSERT_EQ(layout_->pages(), 1U);
    const Sheet part(*layout_, 0, paper_);
    lay_out("line 201\nline 202\n");
    const Sheet alone(*layout_, 0, paper_);
    EXPECT_GT(part.ink(), alone.ink() + 20); // "201" and "202" against "1" and "2"
}

TEST_F(PrintLayoutTest, WideTabsAndANarrowSheetStillFit) {
    look_.tab_width = 8;
    paper_ = vermilion::print_paper(100.0, 100.0, PrintPaper{}, 1.0);
    lay_out("\t\t\t\tdeep\n" + std::string(5000, 'x') + "\n");
    EXPECT_GT(layout_->pages(), 20U);
    const Sheet sheet(*layout_, layout_->pages() - 1, paper_);
    EXPECT_GT(sheet.ink(), 0);
}

TEST_F(PrintLayoutTest, APageThatThereIsNotIsNotDrawn) {
    lay_out("one\n");
    const Sheet sheet(*layout_, 7, paper_);
    EXPECT_EQ(sheet.ink(), 0);
}

TEST_F(PrintLayoutTest, AnUnusableFontAndANameOfAnyKindAreTaken) {
    look_.font = ",,, \u201c%s\u201d 99999";
    look_.name = std::string(4000, 'n') + "\n<b>&\u05d0";
    look_.options.line_numbers = true;
    lay_out("\u05e9\u05dc\u05d5\u05dd \u3042 \U0001f600 \x01\x02 e\u0301\n");
    ASSERT_EQ(layout_->pages(), 1U);
    const Sheet sheet(*layout_, 0, paper_);
    EXPECT_GT(sheet.ink(), 0);
    EXPECT_EQ(sheet.ink(right() + 1, 0, sheet.width(), sheet.height()), 0);
}

// The colours are worked out as the layout goes on, so its time grows with the text and no faster.
TEST_F(PrintLayoutTest, OneStepIsShortAndTheWholeDoesNotGrowFasterThanTheText) {
    std::string text;
    for (int i = 0; i < 6000; ++i) {
        text += "    if (a[" + std::to_string(i) + "] == 'x') { return \"text\"; } // why\n";
    }
    const auto buffer = document(text, "cpp");
    text_ = std::make_unique<PrintText>(buffer.get());
    layout_ = std::make_unique<PrintLayout>(*text_, text_->all(), look_, paper_, print_context());
    int steps = 0;
    double before = 0.0;
    while (!layout_->step()) {
        ++steps;
        EXPECT_GE(layout_->progress(), before);
        before = layout_->progress();
        ASSERT_LT(steps, 2000); // 50 seconds of work
    }
    EXPECT_GT(steps, 1);
    EXPECT_GT(layout_->pages(), 80U);
}

// Lines without a colour in a language that has some: looking for the next colour must end with the
// line, for it can be at the far end of the text.
TEST_F(PrintLayoutTest, ALongTextWithoutColoursIsNotSearchedToItsEndForEveryLine) {
    const auto buffer = document(lines(60000), "sh");
    text_ = std::make_unique<PrintText>(buffer.get());
    layout_ = std::make_unique<PrintLayout>(*text_, text_->all(), look_, paper_, print_context());
    int steps = 0;
    while (!layout_->step()) {
        ASSERT_LT(++steps, 1000); // 25 seconds of work, and usually one or two
    }
    EXPECT_GT(layout_->pages(), 500U);
}

} // namespace
