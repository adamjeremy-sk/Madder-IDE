// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the look of the editor pages on a real display: EditorPage::apply_look, and
// DocumentTabs::set_look giving it to the pages that are open and the ones made later.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <filesystem>
#include <memory>
#include <string>
#include <system_error>

#include "core/document_list.h"
#include "core/editor_look.h"
#include "test_resource.h"
#include "ui/document_tabs.h"
#include "ui/editor_page.h"
#include "ui/editor_text_view.h"
#include "ui/font_css.h"

namespace {

namespace fs = std::filesystem;
using vermilion::DocumentList;
using vermilion::EditorLook;
using vermilion::ui::DocumentTabs;
using vermilion::ui::EditorPage;
using vermilion::ui::kEditorFontClass;

constexpr char kLightScheme[] = "vermilion-classic";
constexpr char kDarkScheme[] = "vermilion-classic-dark";

bool g_display = false;

// The test's own cache folder: XDG_CACHE_HOME points here before GLib is asked for the cache
// folder, so the tests never write into the real cache of the person who runs them.
std::string& cache_root() {
    static std::string root;
    return root;
}

// Every test needs GTK on a real display; without one (a build server) they are skipped.
class LookTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-look-XXXXXX", nullptr);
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
        fs::remove_all(cache_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
    }

    static EditorPage::Callbacks quiet_callbacks() {
        return EditorPage::Callbacks{
            [] {},       [](int) {},
            [](bool) {}, [] {},
            [](int) {},  [](vermilion::ui::DocumentLoader::Outcome, const std::string&) {},
            [](int) {},  [](vermilion::ui::DocumentSaver::Outcome, const std::string&) {},
            [] {}};
    }

    static DocumentTabs::Callbacks tabs_callbacks(int* changes) {
        return DocumentTabs::Callbacks{
            [changes] { ++*changes; },
            [](vermilion::DocumentId) {},
            [](const std::string&) {},
            [](const std::string&, const std::string&) {},
            [](vermilion::DocumentId, vermilion::ui::DocumentSaver::Outcome, const std::string&) {},
            [](vermilion::DocumentId) {},
            [](vermilion::DocumentId) {}};
    }

    static std::string scheme_id(const EditorPage& page) {
        GtkSourceStyleScheme* scheme =
            gtk_source_buffer_get_style_scheme(page.buffer()); // borrowed
        return scheme != nullptr ? gtk_source_style_scheme_get_id(scheme) : "";
    }

    static GtkSourceView* source_view(const EditorPage& page) {
        return GTK_SOURCE_VIEW(page.view());
    }

    static EditorLook dark_look() {
        EditorLook look;
        look.dark = true;
        look.highlight_current_line = false;
        look.tab_width = 8;
        look.auto_indent = false;
        look.highlight_matching_brackets = true;
        return look;
    }
};

TEST_F(LookTest, ANewPageHasTheDefaultLook) {
    EditorPage page(quiet_callbacks());
    EXPECT_EQ(scheme_id(page), std::string(kLightScheme));
    EXPECT_TRUE(gtk_source_view_get_highlight_current_line(source_view(page)));
    EXPECT_EQ(gtk_source_view_get_tab_width(source_view(page)), 4u);
    EXPECT_TRUE(gtk_source_view_get_insert_spaces_instead_of_tabs(source_view(page)));
    EXPECT_TRUE(gtk_widget_has_css_class(page.view(), kEditorFontClass));
}

// ui/typewriter_scroll.h makes the space below the text, so it tells that the mode is on.
TEST_F(LookTest, TypewriterModeIsTheLooksToTurnOn) {
    EditorPage page(quiet_callbacks());
    GtkWindow* window = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed below
    gtk_window_set_default_size(window, 500, 400);
    gtk_window_set_child(window, page.widget());
    gtk_window_present(window);
    EditorLook look;
    look.typewriter_mode = true;
    page.apply_look(look);
    const gint64 end = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (gtk_text_view_get_bottom_margin(GTK_TEXT_VIEW(page.view())) < 100 &&
           g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
    }
    EXPECT_GE(gtk_text_view_get_bottom_margin(GTK_TEXT_VIEW(page.view())), 100);
    page.apply_look(EditorLook{});
    EXPECT_EQ(gtk_text_view_get_bottom_margin(GTK_TEXT_VIEW(page.view())), 0);
    gtk_window_set_child(window, nullptr);
    gtk_window_destroy(window);
}

// A reload puts the cursor back where it was, which is no move of the person's: who had scrolled
// away from the cursor stays there, and otherwise the line is in the middle again.
TEST_F(LookTest, AReloadKeepsThePlaceInTypewriterMode) {
    EditorPage page(quiet_callbacks());
    GtkWindow* window = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed below
    gtk_window_set_default_size(window, 500, 400);
    gtk_window_set_child(window, page.widget());
    EditorLook look;
    look.typewriter_mode = true;
    page.apply_look(look);
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(page.buffer()); // borrowed
    std::string text;
    for (int i = 0; i < 300; ++i) {
        text += "a line\n";
    }
    gtk_text_buffer_set_text(buffer, text.c_str(), -1);
    gtk_window_present(window);
    GtkAdjustment* scroll = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(page.view()));
    const auto settle = [scroll] { // until nothing has moved for a while, on a busy computer too
        double value = -1;
        for (int still = 0; still < 300; ++still) {
            g_main_context_iteration(nullptr, FALSE);
            g_usleep(1000);
            if (gtk_adjustment_get_value(scroll) != value) {
                value = gtk_adjustment_get_value(scroll);
                still = 0;
            }
        }
    };
    const auto put_back = [&](const EditorPage::ViewPosition& place) {
        gtk_text_buffer_set_text(buffer, ("one more\n" + text).c_str(), -1);
        page.restore_view_position(place);
        settle();
    };
    settle();
    GtkTextIter line;
    gtk_text_buffer_get_iter_at_line(buffer, &line, 150);
    gtk_text_buffer_place_cursor(buffer, &line);
    settle();
    const double middle = gtk_adjustment_get_value(scroll);
    ASSERT_GT(middle, 500.0);
    EXPECT_TRUE(page.view_position().centred);
    put_back(page.view_position());
    EXPECT_NEAR(gtk_adjustment_get_value(scroll), middle, 1.0);
    EXPECT_TRUE(page.view_position().centred);

    EditorPage::ViewPosition away = page.view_position();
    away.centred = false; // as after a turn of the wheel
    away.scroll = 120.0;
    put_back(away);
    EXPECT_NEAR(gtk_adjustment_get_value(scroll), 120.0, 1.0);
    EXPECT_FALSE(page.view_position().centred);
    gtk_window_set_child(window, nullptr);
    gtk_window_destroy(window);
}

TEST_F(LookTest, TheDarkLookChangesTheSchemeTheLineAndTheTab) {
    EditorPage page(quiet_callbacks());
    page.apply_look(dark_look());
    EXPECT_EQ(scheme_id(page), std::string(kDarkScheme));
    EXPECT_FALSE(gtk_source_view_get_highlight_current_line(source_view(page)));
    EXPECT_EQ(gtk_source_view_get_tab_width(source_view(page)), 8u);
    EXPECT_TRUE(gtk_source_view_get_insert_spaces_instead_of_tabs(source_view(page)));
}

TEST_F(LookTest, TheLightLookComesBack) {
    EditorPage page(quiet_callbacks());
    page.apply_look(dark_look());
    page.apply_look(EditorLook{});
    EXPECT_EQ(scheme_id(page), std::string(kLightScheme));
    EXPECT_TRUE(gtk_source_view_get_highlight_current_line(source_view(page)));
    EXPECT_EQ(gtk_source_view_get_tab_width(source_view(page)), 4u);
}

TEST_F(LookTest, TheMisspeltWordsDotsFollowTheScheme) {
    EditorPage page(quiet_callbacks());
    ASSERT_TRUE(vermilion::ui::is_editor_text_view(page.view()));
    const auto colour = [&page] {
        const GdkRGBA rgba = vermilion::ui::editor_text_view_underline_colour(page.view());
        g_autofree char* text = gdk_rgba_to_string(&rgba);
        return std::string(text);
    };
    const auto named = [](const char* hex) {
        GdkRGBA rgba{};
        gdk_rgba_parse(&rgba, hex);
        g_autofree char* text = gdk_rgba_to_string(&rgba);
        return std::string(text);
    };
    EXPECT_EQ(colour(), named(vermilion::ui::kMisspeltLight));
    page.apply_look(dark_look());
    EXPECT_EQ(colour(), named(vermilion::ui::kMisspeltDark));
    page.apply_look(EditorLook{});
    EXPECT_EQ(colour(), named(vermilion::ui::kMisspeltLight));
}

TEST_F(LookTest, TheClassIsOnTheTextViewOnceAndOnlyThere) {
    EditorPage page(quiet_callbacks());
    page.apply_look(dark_look());
    page.apply_look(dark_look());
    EXPECT_TRUE(gtk_widget_has_css_class(page.view(), kEditorFontClass));
    EXPECT_FALSE(gtk_widget_has_css_class(page.widget(), kEditorFontClass));
}

TEST_F(LookTest, TheTextTheCursorAndTheModifiedFlagStay) {
    EditorPage page(quiet_callbacks());
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(page.buffer()); // borrowed
    gtk_text_buffer_set_text(buffer, "one\ntwo\nthree", -1);
    gtk_text_buffer_set_modified(buffer, FALSE);
    GtkTextIter place;
    gtk_text_buffer_get_iter_at_offset(buffer, &place, 6);
    gtk_text_buffer_place_cursor(buffer, &place);
    page.apply_look(dark_look());
    EXPECT_EQ(page.text(), std::string("one\ntwo\nthree"));
    EXPECT_FALSE(gtk_text_buffer_get_modified(buffer));
    gtk_text_buffer_get_iter_at_mark(buffer, &place, gtk_text_buffer_get_insert(buffer));
    EXPECT_EQ(gtk_text_iter_get_offset(&place), 6);
}

TEST_F(LookTest, TheTabsHaveTheDefaultLookAtFirst) {
    DocumentList list;
    int changes = 0;
    DocumentTabs tabs(list, tabs_callbacks(&changes));
    EXPECT_TRUE(tabs.look() == EditorLook{});
    tabs.add_untitled();
    ASSERT_NE(tabs.active_editor(), nullptr);
    EXPECT_EQ(scheme_id(*tabs.active_editor()), std::string(kLightScheme));
}

TEST_F(LookTest, SetLookReachesTheOpenPages) {
    DocumentList list;
    int changes = 0;
    DocumentTabs tabs(list, tabs_callbacks(&changes));
    tabs.add_untitled();
    tabs.add_untitled();
    tabs.set_look(dark_look());
    EXPECT_TRUE(tabs.look() == dark_look());
    ASSERT_EQ(list.records().size(), std::size_t{2});
    for (const vermilion::DocumentRecord& record : list.records()) {
        EditorPage* page = tabs.editor(record.id); // borrowed
        ASSERT_NE(page, nullptr);
        EXPECT_EQ(scheme_id(*page), std::string(kDarkScheme));
        EXPECT_EQ(gtk_source_view_get_tab_width(source_view(*page)), 8u);
        EXPECT_FALSE(gtk_source_view_get_highlight_current_line(source_view(*page)));
    }
}

TEST_F(LookTest, APageMadeLaterHasTheLookToo) {
    DocumentList list;
    int changes = 0;
    DocumentTabs tabs(list, tabs_callbacks(&changes));
    tabs.set_look(dark_look());
    tabs.add_untitled();
    ASSERT_NE(tabs.active_editor(), nullptr);
    EXPECT_EQ(scheme_id(*tabs.active_editor()), std::string(kDarkScheme));
    EXPECT_EQ(gtk_source_view_get_tab_width(source_view(*tabs.active_editor())), 8u);
}

TEST_F(LookTest, SetLookTellsTheWindow) {
    DocumentList list;
    int changes = 0;
    DocumentTabs tabs(list, tabs_callbacks(&changes));
    tabs.add_untitled();
    changes = 0;
    tabs.set_look(dark_look());
    EXPECT_EQ(changes, 1);
}

TEST_F(LookTest, ANewPageIndentsAndLeavesBracketsUnshaded) {
    EditorPage page(quiet_callbacks());
    EXPECT_TRUE(gtk_source_view_get_auto_indent(source_view(page)));
    EXPECT_FALSE(gtk_source_buffer_get_highlight_matching_brackets(page.buffer()));
}

TEST_F(LookTest, TheLookSwitchesIndentAndBracketsBothWays) {
    EditorPage page(quiet_callbacks());
    page.apply_look(dark_look());
    EXPECT_FALSE(gtk_source_view_get_auto_indent(source_view(page)));
    EXPECT_TRUE(gtk_source_buffer_get_highlight_matching_brackets(page.buffer()));
    page.apply_look(EditorLook{});
    EXPECT_TRUE(gtk_source_view_get_auto_indent(source_view(page)));
    EXPECT_FALSE(gtk_source_buffer_get_highlight_matching_brackets(page.buffer()));
}

TEST_F(LookTest, EachEditingSwitchActsAlone) {
    EditorPage page(quiet_callbacks());
    EditorLook look;
    look.auto_indent = false;
    page.apply_look(look);
    EXPECT_FALSE(gtk_source_view_get_auto_indent(source_view(page)));
    EXPECT_FALSE(gtk_source_buffer_get_highlight_matching_brackets(page.buffer()));
    look = EditorLook{};
    look.highlight_matching_brackets = true;
    page.apply_look(look);
    EXPECT_TRUE(gtk_source_view_get_auto_indent(source_view(page)));
    EXPECT_TRUE(gtk_source_buffer_get_highlight_matching_brackets(page.buffer()));
}

TEST_F(LookTest, SetLookGivesTheEditingSwitchesToEveryPage) {
    DocumentList list;
    int changes = 0;
    DocumentTabs tabs(list, tabs_callbacks(&changes));
    tabs.add_untitled();
    tabs.add_untitled();
    tabs.set_look(dark_look());
    tabs.add_untitled();
    ASSERT_EQ(list.records().size(), std::size_t{3});
    for (const vermilion::DocumentRecord& record : list.records()) {
        EditorPage* page = tabs.editor(record.id); // borrowed
        ASSERT_NE(page, nullptr);
        EXPECT_FALSE(gtk_source_view_get_auto_indent(source_view(*page)));
        EXPECT_TRUE(gtk_source_buffer_get_highlight_matching_brackets(page->buffer()));
    }
}

TEST_F(LookTest, SetLookWithoutPagesIsFine) {
    DocumentList list;
    int changes = 0;
    DocumentTabs tabs(list, tabs_callbacks(&changes));
    tabs.set_look(dark_look());
    EXPECT_TRUE(tabs.look() == dark_look());
}

} // namespace
