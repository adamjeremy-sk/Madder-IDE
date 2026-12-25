// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the copy of a document that is printed. They need a display for the text buffers' tags.

#include <gtest/gtest.h>
#include <gtksourceview/gtksource.h>

#include <string>

#include "print_test_util.h"
#include "ui/print_text.h"

namespace {

using print_test::document;
using vermilion::ui::PrintPart;
using vermilion::ui::PrintText;

class PrintTextTest : public ::testing::Test {
protected:
    void SetUp() override {
        if (!print_test::display()) {
            GTEST_SKIP() << "no display";
        }
    }
};

// The colours that `line` gets, as "begin-end #rrggbb;" for each run.
std::string colours(PrintText& text, std::size_t line) {
    const PrintPart all = text.all();
    text.colour_lines(all, 0, all.lines());
    const auto list = text.attributes(all, line, 0, text.line(all, line).size());
    std::string result;
    GSList* attributes = pango_attr_list_get_attributes(list.get());
    for (GSList* at = attributes; at != nullptr; at = at->next) {
        auto* attribute = static_cast<PangoAttribute*>(at->data);
        if (attribute->klass->type == PANGO_ATTR_FOREGROUND) {
            char* colour =
                pango_color_to_string(&reinterpret_cast<PangoAttrColor*>(attribute)->color);
            result += std::to_string(attribute->start_index) + "-" +
                      std::to_string(attribute->end_index) + " " + colour + ";";
            g_free(colour);
        }
        pango_attribute_destroy(attribute);
    }
    g_slist_free(attributes);
    return result;
}

TEST_F(PrintTextTest, LinesWithoutTheirEndsAndNoLineAfterTheLastEnd) {
    const auto buffer = document("one\r\ntwo\n\nfour\n");
    PrintText text(buffer.get());
    const PrintPart all = text.all();
    ASSERT_EQ(all.lines(), 4U);
    EXPECT_EQ(text.line(all, 0), "one");
    EXPECT_EQ(text.line(all, 1), "two");
    EXPECT_EQ(text.line(all, 2), "");
    EXPECT_EQ(text.line(all, 3), "four");
    EXPECT_FALSE(text.has_selection());
}

TEST_F(PrintTextTest, AnEmptyDocumentHasOneLine) {
    const auto buffer = document("");
    PrintText text(buffer.get());
    ASSERT_EQ(text.all().lines(), 1U);
    EXPECT_EQ(text.line(text.all(), 0), "");
}

TEST_F(PrintTextTest, TheSelectionBeginsAndEndsInsideItsLines) {
    const auto buffer = document("one\ntwo\nthree\n");
    print_test::select(buffer.get(), 9, 5); // backwards, "wo\nt"
    PrintText text(buffer.get());
    ASSERT_TRUE(text.has_selection());
    const PrintPart part = text.selection();
    ASSERT_EQ(part.lines(), 2U);
    EXPECT_EQ(part.first_line, 1);
    EXPECT_EQ(text.line(part, 0), "wo");
    EXPECT_EQ(text.line(part, 1), "t");
}

TEST_F(PrintTextTest, ASelectionOfWholeLinesHasNoEmptyLastLine) {
    const auto buffer = document("one\ntwo\nthree\n");
    print_test::select(buffer.get(), 0, 8);
    PrintText text(buffer.get());
    EXPECT_EQ(text.selection().lines(), 2U);
}

TEST_F(PrintTextTest, WhatComesAfterDoesNotChangeTheCopy) {
    const auto buffer = document("before\n");
    PrintText text(buffer.get());
    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(buffer.get()), "after", -1);
    EXPECT_EQ(text.line(text.all(), 0), "before");
}

TEST_F(PrintTextTest, TheLanguageGivesColoursInBytes) {
    const auto buffer = document("/* \u00e9 */ int a;\n", "c");
    PrintText text(buffer.get());
    const std::string got = colours(text, 0);
    EXPECT_EQ(got.rfind("0-8 #", 0), 0U) << got; // the comment: seven characters, eight bytes
    EXPECT_NE(got.find(";9-12 #"), std::string::npos) << got;
}

// The colours of the light scheme, whatever scheme the document is shown in.
TEST_F(PrintTextTest, ADarkDocumentPrintsLikeALightOne) {
    const auto buffer = document("int a = 1; // one\n", "c");
    PrintText light(buffer.get());
    GtkSourceStyleSchemeManager* schemes = gtk_source_style_scheme_manager_get_default();
    gtk_source_buffer_set_style_scheme(
        buffer.get(), gtk_source_style_scheme_manager_get_scheme(schemes, "Adwaita-dark"));
    PrintText dark(buffer.get());
    const std::string expected = colours(light, 0);
    EXPECT_FALSE(expected.empty());
    EXPECT_EQ(colours(dark, 0), expected);
}

TEST_F(PrintTextTest, PlainTextHasNoColours) {
    const auto buffer = document("int a = 1;\n");
    PrintText text(buffer.get());
    EXPECT_EQ(colours(text, 0), "");
}

} // namespace
