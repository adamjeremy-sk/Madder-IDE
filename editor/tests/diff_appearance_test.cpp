// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff window's own look on a real display (the tests skip without one): the
// settings and the desktop's answer, given to the style, the font style and the launcher.

#include "ui/diff_appearance.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <system_error>

#include "core/colour_mode.h"
#include "core/diff_job.h"
#include "core/editor_look.h"
#include "core/editor_settings.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_app.h"
#include "test_resource.h"
#include "ui/diff_colours.h"
#include "ui/diff_pane.h"
#include "ui/diff_text_view.h"
#include "ui/editor_scheme.h"
#include "ui/font_style.h"
#include "ui/style.h"

namespace {

using diff_pane_harness::colours_of;
using diff_pixels::spin_until;
using vermilion::ColourMode;
using vermilion::DiffRequest;
using vermilion::EditorLook;
using vermilion::EditorSettings;
using vermilion::SideSource;
using vermilion::SourceKind;
using vermilion::ui::DiffAppearance;
using vermilion::ui::DiffLauncher;
using vermilion::ui::DiffPane;
using vermilion::ui::FontStyle;
using vermilion::ui::Style;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the launcher tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

SideSource text_side(const std::string& text, bool left) {
    SideSource source;
    source.kind = SourceKind::Text;
    source.text = text;
    source.name = std::string(left ? vermilion::kDiskName : vermilion::kEditorName);
    source.place = std::string(left ? vermilion::kDiskPlace : vermilion::kEditorPlace);
    return source;
}

// The paint colours of the dark or the light scheme, as the panes show them.
std::string scheme_colours(bool dark) {
    return colours_of(vermilion::ui::diff_shade_colours(vermilion::ui::editor_scheme(dark), dark));
}

std::string pane_colours(DiffPane& pane) {
    return colours_of(vermilion::ui::diff_text_view_paint(pane.view())->colours);
}

unsigned pane_tab_width(DiffPane& pane) {
    return gtk_source_view_get_tab_width(GTK_SOURCE_VIEW(pane.view()));
}

class DiffAppearanceTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-appearance-XXXXXX", nullptr);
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

    // The theme name is put back after each test, as in the SystemTheme tests.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        static GtkApplication* const app =
            test_app::registered("io.github.adamjeremy_sk.VermilionDiffAppearanceTest");
        ASSERT_NE(app, nullptr);
        settings_ = gtk_settings_get_default(); // borrowed
        gchar* raw = nullptr;
        g_object_get(settings_, "gtk-theme-name", &raw, nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> owned(raw, &g_free);
        original_theme_ = owned ? owned.get() : "";
        set_theme("Plain");
        // A style of an earlier test may have left GTK's dark flag set.
        g_object_set(settings_, "gtk-application-prefer-dark-theme", FALSE, nullptr);
        launcher_ = std::make_unique<DiffLauncher>(app, [] { return std::string("10:00:00"); });
    }

    void TearDown() override {
        if (!g_display) {
            return;
        }
        appearance_.reset();
        launcher_.reset();
        set_theme(original_theme_);
        g_object_set(settings_, "gtk-application-prefer-dark-theme", FALSE, nullptr);
    }

    void set_theme(const std::string& name) {
        g_object_set(settings_, "gtk-theme-name", name.c_str(), nullptr);
    }

    // Opens the diff window on two small texts and waits until both panes are filled.
    void open_window() {
        DiffLauncher::Request request;
        request.left_label = "On disk: a.txt";
        request.right_label = "In the editor: a.txt";
        request.take = []() -> std::optional<DiffRequest> {
            DiffRequest sides;
            sides.left = text_side("a\n", true);
            sides.right = text_side("b\n", false);
            return sides;
        };
        launcher_->compare(std::move(request));
        ASSERT_TRUE(spin_until([this] { return !launcher_->busy(); }));
    }

    DiffPane& left() { return launcher_->window()->view().left(); }
    DiffPane& right() { return launcher_->window()->view().right(); }

    GtkSettings* settings_ = nullptr;
    std::string original_theme_;
    std::unique_ptr<DiffLauncher> launcher_;
    std::unique_ptr<DiffAppearance> appearance_; // before launcher_ in TearDown
};

TEST_F(DiffAppearanceTest, TheSettingsAreGivenAtOnce) {
    std::unique_ptr<Style> style = Style::install(vermilion::Theme::ClassicLight);
    std::unique_ptr<FontStyle> font = FontStyle::install();
    ASSERT_NE(style, nullptr);
    ASSERT_NE(font, nullptr);
    EditorSettings values;
    values.colour_mode = ColourMode::Dark;
    values.tab_width = 8;
    values.font = "Monospace 13";
    values.long_line_limit = 20000;
    appearance_ =
        std::make_unique<DiffAppearance>(style.get(), font.get(), *launcher_, values, false);
    EXPECT_TRUE(style->dark());
    EXPECT_EQ(font->font(), std::string("Monospace 13"));
    EXPECT_EQ(launcher_->long_line_limit(), std::uint64_t{20000});
    open_window();
    for (DiffPane* pane : {&left(), &right()}) {
        EXPECT_EQ(pane_tab_width(*pane), 8u);
        EXPECT_EQ(pane_colours(*pane), scheme_colours(true));
    }
    appearance_.reset();
    style.reset();
}

TEST_F(DiffAppearanceTest, AnOpenWindowTakesTheLookAtOnce) {
    open_window();
    EditorSettings values;
    values.colour_mode = ColourMode::Dark;
    values.tab_width = 8;
    appearance_ = std::make_unique<DiffAppearance>(nullptr, nullptr, *launcher_, values, false);
    for (DiffPane* pane : {&left(), &right()}) {
        EXPECT_EQ(pane_tab_width(*pane), 8u);
        EXPECT_EQ(pane_colours(*pane), scheme_colours(true));
    }
    EXPECT_EQ(launcher_->long_line_limit(),
              static_cast<std::uint64_t>(vermilion::settings::kLongLineLimitDefault));
}

TEST_F(DiffAppearanceTest, FollowSystemFollowsTheDesktop) {
    std::unique_ptr<Style> style = Style::install(vermilion::Theme::ClassicLight);
    ASSERT_NE(style, nullptr);
    EditorSettings values;
    values.colour_mode = ColourMode::System;
    appearance_ = std::make_unique<DiffAppearance>(style.get(), nullptr, *launcher_, values, false);
    open_window();
    EXPECT_FALSE(style->dark());
    EXPECT_EQ(pane_colours(left()), scheme_colours(false));
    set_theme("Plain-dark");
    EXPECT_FALSE(style->dark()) << "the change waits 100 ms";
    ASSERT_TRUE(spin_until([&] { return style->dark(); }));
    for (DiffPane* pane : {&left(), &right()}) {
        EXPECT_EQ(pane_colours(*pane), scheme_colours(true));
    }
    set_theme("Plain");
    ASSERT_TRUE(spin_until([&] { return !style->dark(); }));
    EXPECT_EQ(pane_colours(right()), scheme_colours(false));
    appearance_.reset();
    style.reset();
}

TEST_F(DiffAppearanceTest, TheThemeNameAtTheStartCounts) {
    set_theme("Plain-dark");
    EditorSettings values;
    values.colour_mode = ColourMode::System;
    appearance_ = std::make_unique<DiffAppearance>(nullptr, nullptr, *launcher_, values, false);
    open_window();
    EXPECT_EQ(pane_colours(left()), scheme_colours(true));
}

TEST_F(DiffAppearanceTest, TheDarkFlagOfTheStartCounts) {
    g_object_set(settings_, "gtk-application-prefer-dark-theme", TRUE, nullptr);
    std::unique_ptr<Style> style = Style::install(vermilion::Theme::ClassicLight);
    ASSERT_NE(style, nullptr);
    ASSERT_TRUE(style->prefer_dark_at_start());
    EditorSettings values;
    values.colour_mode = ColourMode::System;
    appearance_ = std::make_unique<DiffAppearance>(style.get(), nullptr, *launcher_, values, false);
    EXPECT_TRUE(style->dark());
    open_window();
    EXPECT_EQ(pane_colours(left()), scheme_colours(true));
    appearance_.reset();
    style.reset();
}

TEST_F(DiffAppearanceTest, NothingIsFollowedAfterItIsGone) {
    std::unique_ptr<Style> style = Style::install(vermilion::Theme::ClassicLight);
    ASSERT_NE(style, nullptr);
    EditorSettings values;
    values.colour_mode = ColourMode::System;
    appearance_ = std::make_unique<DiffAppearance>(style.get(), nullptr, *launcher_, values, false);
    open_window();
    set_theme("Plain-dark");
    appearance_.reset();
    const gint64 until = g_get_monotonic_time() + 300 * 1000;
    spin_until([until] { return g_get_monotonic_time() > until; });
    EXPECT_FALSE(style->dark());
    EXPECT_EQ(pane_colours(left()), scheme_colours(false));
    style.reset();
}

TEST_F(DiffAppearanceTest, TheLimitReachesATakeThatReadsIt) {
    EXPECT_EQ(launcher_->long_line_limit(),
              static_cast<std::uint64_t>(vermilion::settings::kLongLineLimitDefault));
    EditorSettings values;
    values.long_line_limit = 10000; // the lowest that Settings allows
    appearance_ = std::make_unique<DiffAppearance>(nullptr, nullptr, *launcher_, values, false);
    DiffLauncher::Request request;
    request.left_label = "a.txt";
    request.right_label = "b.txt";
    request.take = [this]() -> std::optional<DiffRequest> {
        DiffRequest sides;
        sides.left = text_side("short\n", true);
        sides.right = text_side(std::string(10001, 'x') + "\n", false);
        sides.long_line_limit = launcher_->long_line_limit();
        return sides;
    };
    launcher_->compare(std::move(request));
    ASSERT_TRUE(spin_until([this] { return !launcher_->busy(); }));
    EXPECT_EQ(launcher_->window()->view().message(),
              "A line is too long to compare: the text in the editor has a line of 10,001 "
              "characters, and the limit in Settings is 10,000.");
    appearance_->apply_long_line_limit(20000);
    launcher_->window()->refresh();
    ASSERT_TRUE(spin_until([this] { return !launcher_->busy(); }));
    EXPECT_EQ(launcher_->window()->view().message(),
              "Change 1 of 1: line 1 on disk, line 1 in the editor");
}

TEST_F(DiffAppearanceTest, EachPartGoesWhereItBelongs) {
    std::unique_ptr<Style> style = Style::install(vermilion::Theme::ClassicLight);
    std::unique_ptr<FontStyle> font = FontStyle::install();
    ASSERT_NE(style, nullptr);
    ASSERT_NE(font, nullptr);
    appearance_ = std::make_unique<DiffAppearance>(style.get(), font.get(), *launcher_,
                                                   EditorSettings{}, false);
    open_window();
    appearance_->apply_theme(vermilion::Theme::ClassicDark);
    EXPECT_TRUE(style->dark());
    EXPECT_EQ(pane_colours(left()), scheme_colours(false)) << "the palette is not the look";
    EditorLook look;
    look.dark = true;
    look.tab_width = 8;
    look.font = "Monospace 11";
    appearance_->apply_look(look);
    EXPECT_EQ(font->font(), std::string("Monospace 11"));
    EXPECT_EQ(pane_tab_width(right()), 8u);
    EXPECT_EQ(pane_colours(right()), scheme_colours(true));
    appearance_->apply_long_line_limit(777);
    EXPECT_EQ(launcher_->long_line_limit(), std::uint64_t{777});
    appearance_.reset();
    style.reset();
}

} // namespace
