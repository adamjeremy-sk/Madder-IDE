// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of what is remembered from one print to the next.

#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <fstream>
#include <sstream>
#include <string>

#include "open_test_dir.h"
#include "ui/print_setup.h"

namespace {

using vermilion::PrintOptions;
using vermilion::ui::PrintSetup;

class PrintSetupTest : public open_test::OpenTestDir {
protected:
    std::string file() const { return path_of("print.ini"); }

    void put(const std::string& text) const { std::ofstream(file(), std::ios::binary) << text; }

    std::string written() const {
        std::ostringstream text;
        text << std::ifstream(file(), std::ios::binary).rdbuf();
        return text.str();
    }

    static std::string paper(const PrintSetup& setup) {
        const auto page = setup.page_setup();
        return gtk_paper_size_get_name(gtk_page_setup_get_paper_size(page.get()));
    }
};

TEST_F(PrintSetupTest, WithoutAFileTheDefaultsHoldAndNothingIsWritten) {
    PrintSetup setup(file());
    EXPECT_EQ(setup.options(), PrintOptions{});
    EXPECT_EQ(paper(setup), gtk_paper_size_get_default());
    EXPECT_EQ(gtk_print_settings_get_printer(setup.settings().get()), nullptr);
    setup.set_options(PrintOptions{});
    setup.save();
    EXPECT_EQ(written(), "");
}

TEST_F(PrintSetupTest, TheTicksAreRemembered) {
    PrintOptions options;
    options.line_numbers = true;
    options.colours = false;
    {
        PrintSetup setup(file());
        setup.set_options(options);
        setup.save();
    }
    EXPECT_EQ(PrintSetup(file()).options(), options);
}

TEST_F(PrintSetupTest, ThePaperAndThePrinterAreRememberedAndThePrintIsNot) {
    {
        PrintSetup setup(file());
        const auto settings = setup.settings();
        gtk_print_settings_set_printer(settings.get(), "Office \u00e9");
        gtk_print_settings_set_duplex(settings.get(), GTK_PRINT_DUPLEX_HORIZONTAL);
        gtk_print_settings_set_n_copies(settings.get(), 40);
        gtk_print_settings_set(settings.get(), GTK_PRINT_SETTINGS_OUTPUT_URI, "file:///tmp/x.pdf");
        const auto page = setup.page_setup();
        GtkPaperSize* legal = gtk_paper_size_new("na_legal");
        gtk_page_setup_set_paper_size(page.get(), legal);
        gtk_paper_size_free(legal);
        gtk_page_setup_set_orientation(page.get(), GTK_PAGE_ORIENTATION_LANDSCAPE);
        setup.take(settings.get(), page.get());
        setup.save();
    }
    const PrintSetup setup(file());
    EXPECT_EQ(paper(setup), "na_legal");
    EXPECT_EQ(gtk_page_setup_get_orientation(setup.page_setup().get()),
              GTK_PAGE_ORIENTATION_LANDSCAPE);
    const auto settings = setup.settings();
    EXPECT_STREQ(gtk_print_settings_get_printer(settings.get()), "Office \u00e9");
    EXPECT_EQ(gtk_print_settings_get_duplex(settings.get()), GTK_PRINT_DUPLEX_HORIZONTAL);
    EXPECT_EQ(gtk_print_settings_get_n_copies(settings.get()), 1);
    EXPECT_EQ(gtk_print_settings_get(settings.get(), GTK_PRINT_SETTINGS_OUTPUT_URI), nullptr);
    EXPECT_EQ(written().find("x.pdf"), std::string::npos);
}

TEST_F(PrintSetupTest, APaperOfOnesOwnKeepsItsSize) {
    {
        PrintSetup setup(file());
        const auto page = setup.page_setup();
        GtkPaperSize* label = gtk_paper_size_new_custom("label", "Label", 62, 100, GTK_UNIT_MM);
        gtk_page_setup_set_paper_size(page.get(), label);
        gtk_paper_size_free(label);
        setup.take(nullptr, page.get());
        setup.save();
    }
    const auto page = PrintSetup(file()).page_setup();
    EXPECT_NEAR(gtk_page_setup_get_paper_width(page.get(), GTK_UNIT_MM), 62.0, 0.5);
    EXPECT_NEAR(gtk_page_setup_get_paper_height(page.get(), GTK_UNIT_MM), 100.0, 0.5);
}

TEST_F(PrintSetupTest, ABadFileGivesTheDefaults) {
    for (const char* text :
         {"not a key file", "[paper]\nname=label\nwidth_mm=-5\nheight_mm=99999999\n",
          "[paper]\nname=\nwidth_mm=abc\n[page]\ncolours=perhaps\n", "[paper]\nname=x\n"}) {
        put(text);
        const PrintSetup setup(file());
        EXPECT_EQ(setup.options(), PrintOptions{}) << text;
        EXPECT_EQ(paper(setup), gtk_paper_size_get_default()) << text;
    }
}

} // namespace
