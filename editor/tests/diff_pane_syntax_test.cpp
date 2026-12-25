// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a diff pane's syntax colouring on a real display (the tests skip without one): the
// language from a file's name, set once the text is in, kept for later texts, and the marker
// rows keeping their own colour over it.

#include "ui/diff_pane.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "core/diff_job.h"
#include "core/editor_look.h"
#include "diff_pane_harness.h"
#include "test_resource.h"
#include "ui/diff_colours.h"
#include "ui/editor_scheme.h"
#include "ui/gtkx/signal.h"

namespace {

using diff_pane_harness::buffer_of;
using diff_pane_harness::hex;
using diff_pane_harness::language_of;
using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using vermilion::DiffReport;
using vermilion::EditorLook;
using vermilion::PaneSide;
using vermilion::ui::DiffPane;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the pane look tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

class DiffPaneSyntaxTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-pane-syntax-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        if (folder) {
            cache_root() = folder.get();
            g_setenv("XDG_CACHE_HOME", cache_root().c_str(), TRUE);
        }
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            test_resource::register_once();
        }
    }

    static void TearDownTestSuite() {
        std::error_code error;
        std::filesystem::remove_all(cache_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
    }
};

// Fills `pane` with `text` (no folds) and waits for its `done`.
void fill(DiffPane& pane, const std::string& text) {
    const DiffReport report = report_of(text, text);
    bool done = false;
    pane.show(report.left_text, report.layout, [&done] { done = true; });
    run_until(done);
    ASSERT_TRUE(done);
}

// The tags at `at` that set a text colour, lowest priority first (as GTK gives them), as
// "#RRGGBBAA" texts.
std::vector<std::string> text_colours_at(const GtkTextIter& at) {
    std::vector<std::string> colours;
    GSList* tags = gtk_text_iter_get_tags(&at); // the list is ours, the tags are the buffer's
    for (GSList* item = tags; item != nullptr; item = item->next) {
        gboolean set = FALSE;
        GdkRGBA* colour = nullptr;
        g_object_get(item->data, "foreground-set", &set, "foreground-rgba", &colour, nullptr);
        std::unique_ptr<GdkRGBA, decltype(&gdk_rgba_free)> owned(colour, &gdk_rgba_free);
        if (set && owned) {
            colours.push_back(hex(*owned));
        }
    }
    g_slist_free(tags);
    return colours;
}

void count_criticals(const gchar*, GLogLevelFlags, const gchar*, gpointer data) {
    ++*static_cast<int*>(data);
}

TEST_F(DiffPaneSyntaxTest, PlainTextUntilAFileIsGiven) {
    DiffPane pane(PaneSide::Left);
    fill(pane, "int main() {}\n");
    EXPECT_EQ(language_of(pane), "");
}

TEST_F(DiffPaneSyntaxTest, TheLanguageComesFromTheFileName) {
    DiffPane pane(PaneSide::Left);
    pane.set_syntax_file("main.cpp");
    fill(pane, "int main() {}\n");
    EXPECT_EQ(language_of(pane), "cpp");
    pane.set_syntax_file("/somewhere/else/CMakeLists.txt");
    fill(pane, "project(a)\n");
    EXPECT_EQ(language_of(pane), "cmake");
}

TEST_F(DiffPaneSyntaxTest, ANameWithoutALanguageIsPlainText) {
    DiffPane pane(PaneSide::Right);
    pane.set_syntax_file("main.cpp");
    fill(pane, "int main() {}\n");
    ASSERT_EQ(language_of(pane), "cpp");
    pane.set_syntax_file("notes.txt");
    fill(pane, "some notes\n");
    EXPECT_EQ(language_of(pane), "");
    pane.set_syntax_file("main.cpp");
    pane.set_syntax_file("/a/folder/");
    fill(pane, "int main() {}\n");
    EXPECT_EQ(language_of(pane), "");
}

TEST_F(DiffPaneSyntaxTest, AnEmptyNameIsPlainTextWithoutACritical) {
    DiffPane pane(PaneSide::Left);
    pane.set_syntax_file("main.cpp");
    int criticals = 0;
    const guint handler =
        g_log_set_handler("GtkSourceView", G_LOG_LEVEL_CRITICAL, &count_criticals, &criticals);
    pane.set_syntax_file("");
    g_log_remove_handler("GtkSourceView", handler);
    EXPECT_EQ(criticals, 0);
    fill(pane, "int main() {}\n");
    EXPECT_EQ(language_of(pane), "");
}

TEST_F(DiffPaneSyntaxTest, TheTextShownKeepsItsLanguageAndLaterTextsTakeTheNewOne) {
    DiffPane pane(PaneSide::Left);
    pane.set_syntax_file("main.cpp");
    fill(pane, "int main() {}\n");
    pane.set_syntax_file("CMakeLists.txt");
    EXPECT_EQ(language_of(pane), "cpp") << "the text shown keeps its language";
    pane.clear();
    fill(pane, "project(a)\n");
    EXPECT_EQ(language_of(pane), "cmake") << "clear() keeps the file for later texts";
}

TEST_F(DiffPaneSyntaxTest, TheLanguageComesOnlyOnceTheTextIsIn) {
    DiffPane pane(PaneSide::Left);
    pane.set_syntax_file("main.cpp");
    std::vector<std::string> attached; // the language of each buffer the view takes, as it takes it
    vermilion::gtkx::SignalConnection watch = vermilion::gtkx::connect<void(GObject*, GParamSpec*)>(
        pane.view(), "notify::buffer",
        [&attached, &pane](GObject*, GParamSpec*) { attached.push_back(language_of(pane)); });
    const DiffReport report = report_of("int a = 1;\nint b = 2;\n", "int a = 1;\nint b = 2;\n");
    bool done = false;
    pane.show(report.left_text, report.layout, [&done] { done = true; });
    EXPECT_EQ(language_of(pane), "") << "the view shows the empty buffer while the text goes in";
    run_until(done);
    ASSERT_TRUE(done);
    ASSERT_FALSE(attached.empty());
    for (const std::string& language : attached) {
        EXPECT_EQ(language, "");
    }
    EXPECT_EQ(language_of(pane), "cpp");
}

TEST_F(DiffPaneSyntaxTest, MarkerRowsKeepTheirColourOverTheSyntaxColours) {
    DiffPane pane(PaneSide::Left);
    pane.apply_look(EditorLook{});
    pane.set_syntax_file("main.cpp");
    std::string left;
    std::string right;
    for (int n = 0; n < 40; ++n) {
        left += "int value = " + std::to_string(n) + ";\n";
        right += (n == 20 ? "int other = " : "int value = ") + std::to_string(n) + ";\n";
    }
    const DiffReport report = report_of(left, right);
    ASSERT_FALSE(report.layout.folds.empty());
    bool done = false;
    pane.show(report.left_text, report.layout, [&done] { done = true; });
    run_until(done);
    ASSERT_TRUE(done);
    ASSERT_EQ(language_of(pane), "cpp");
    GtkTextBuffer* buffer = buffer_of(pane);
    GtkTextIter start;
    GtkTextIter end;
    gtk_text_buffer_get_bounds(buffer, &start, &end);
    gtk_source_buffer_ensure_highlight(GTK_SOURCE_BUFFER(buffer), &start, &end);
    const std::string marker =
        hex(vermilion::ui::diff_marker_text_colour(vermilion::ui::editor_scheme(false), false));
    // The marker row's text starts with a number, which C++ colours.
    GtkTextIter at;
    gtk_text_buffer_get_iter_at_line(buffer, &at, static_cast<int>(report.layout.folds[0].marker));
    const std::vector<std::string> on_marker = text_colours_at(at);
    ASSERT_GE(on_marker.size(), 2u) << "a syntax colour under the marker's";
    EXPECT_EQ(on_marker.back(), marker);
    EXPECT_NE(on_marker.front(), marker);
    // A row that is not a marker shows the syntax colour of its keyword.
    gtk_text_buffer_get_iter_at_line(buffer, &at, static_cast<int>(report.layout.folds[0].end));
    const std::vector<std::string> on_text = text_colours_at(at);
    ASSERT_FALSE(on_text.empty());
    EXPECT_NE(on_text.back(), marker);
}

} // namespace
