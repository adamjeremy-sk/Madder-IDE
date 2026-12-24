// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the band of the current change in a diff pane on a real display (the tests skip
// without one): its rows, its colours from the look, and when it goes away.

#include "ui/diff_pane.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <system_error>

#include "core/diff_fill.h"
#include "core/diff_job.h"
#include "core/editor_look.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_resource.h"
#include "ui/diff_colours.h"
#include "ui/diff_text_view.h"
#include "ui/editor_scheme.h"

namespace {

using diff_pane_harness::colours_of;
using diff_pane_harness::hex;
using diff_pane_harness::kLeft;
using diff_pane_harness::kRight;
using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using diff_pane_harness::Shown;
using vermilion::DiffReport;
using vermilion::EditorLook;
using vermilion::PaneSide;
using vermilion::RowShade;
using vermilion::ui::diff_band_colours;
using vermilion::ui::diff_text_view_paint;
using vermilion::ui::DiffPaint;
using vermilion::ui::DiffPane;
using vermilion::ui::editor_scheme;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the pane look tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

class DiffPaneBandTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-band-XXXXXX", nullptr);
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

EditorLook look_of(bool dark) {
    EditorLook look;
    look.dark = dark;
    return look;
}

bool no_band(const DiffPaint* paint) {
    return paint->band_begin == paint->band_end;
}

// A pane on `side` with the look `dark`, shown in a window and filled with its side of the report
// of kLeft against kRight (rows: 0 a marker, 1 to 13 the same, 14 changed, 15 removed with a
// filler on the right, 16 the same, 17 added with a filler on the left).
class Filled {
public:
    Filled(PaneSide side, bool dark) : pane_(side), shown_(pane_.widget()) {
        pane_.apply_look(look_of(dark));
        const DiffReport report = report_of(kLeft, kRight);
        bool done = false;
        pane_.show(side == PaneSide::Left ? report.left_text : report.right_text, report.layout,
                   [&done] { done = true; });
        run_until(done);
    }

    DiffPane& pane() { return pane_; }

    // The colour in the middle of `row`, 3 pixels from the right edge, drawn after the latest
    // change.
    std::string row(int row) {
        diff_pixels::wait_drawn(pane_.view());
        return diff_pixels::row_pixel(GTK_TEXT_VIEW(pane_.view()), -3, row);
    }

private:
    DiffPane pane_;
    Shown shown_;
};

TEST_F(DiffPaneBandTest, ANewPaneHasNoBandAndTheLightBuiltInBandColours) {
    DiffPane pane(PaneSide::Left);
    const DiffPaint* paint = diff_text_view_paint(pane.view());
    ASSERT_NE(paint, nullptr);
    EXPECT_TRUE(no_band(paint));
    EXPECT_EQ(colours_of(paint->band), colours_of(diff_band_colours(nullptr, false)));
    EXPECT_EQ(hex(paint->band[static_cast<std::size_t>(RowShade::Removed)]), "#FF9494FF");
}

TEST_F(DiffPaneBandTest, TheLookGivesTheBandColoursOfItsScheme) {
    DiffPane pane(PaneSide::Right);
    const DiffPaint* paint = diff_text_view_paint(pane.view());
    ASSERT_NE(paint, nullptr);
    pane.apply_look(look_of(true));
    EXPECT_EQ(colours_of(paint->band), colours_of(diff_band_colours(editor_scheme(true), true)));
    EXPECT_EQ(hex(paint->band[static_cast<std::size_t>(RowShade::Added)]), "#318040FF");
    pane.apply_look(look_of(false));
    EXPECT_EQ(colours_of(paint->band), colours_of(diff_band_colours(editor_scheme(false), false)));
    EXPECT_EQ(hex(paint->band[static_cast<std::size_t>(RowShade::Added)]), "#8CDC8CFF");
}

TEST_F(DiffPaneBandTest, TheRowsOfTheBandArePaintedInTheLightBandColours) {
    Filled left(PaneSide::Left, false);
    const DiffPaint* paint = diff_text_view_paint(left.pane().view());
    ASSERT_NE(paint, nullptr);
    EXPECT_TRUE(no_band(paint));
    EXPECT_EQ(left.row(14), "#FFEC9E");
    left.pane().set_band(14, 16);
    EXPECT_EQ(paint->band_begin, 14U);
    EXPECT_EQ(paint->band_end, 16U);
    EXPECT_EQ(left.row(14), "#FFD84D");
    EXPECT_EQ(left.row(15), "#FF9494");
    EXPECT_EQ(left.row(16), left.row(12));
    EXPECT_EQ(left.row(17), "#E2E2E2");
    // The band moves to the next change.
    left.pane().set_band(17, 18);
    EXPECT_EQ(left.row(14), "#FFEC9E");
    EXPECT_EQ(left.row(15), "#FFC8C8");
    EXPECT_EQ(left.row(17), "#CACACA");
    // And goes away.
    left.pane().set_band(0, 0);
    EXPECT_TRUE(no_band(paint));
    EXPECT_EQ(left.row(17), "#E2E2E2");
}

TEST_F(DiffPaneBandTest, TheRowsOfTheBandArePaintedInTheDarkBandColours) {
    Filled right(PaneSide::Right, true);
    right.pane().set_band(14, 16);
    EXPECT_EQ(right.row(14), "#85731F");
    EXPECT_EQ(right.row(15), "#3C3C3C");
    EXPECT_EQ(right.row(17), "#245A2E");
    right.pane().set_band(17, 18);
    EXPECT_EQ(right.row(14), "#5A4F1A");
    EXPECT_EQ(right.row(15), "#2C2C2C");
    EXPECT_EQ(right.row(17), "#318040");
}

TEST_F(DiffPaneBandTest, ShowAndClearTakeTheBandAway) {
    Filled left(PaneSide::Left, false);
    const DiffPaint* paint = diff_text_view_paint(left.pane().view());
    ASSERT_NE(paint, nullptr);
    left.pane().set_band(14, 16);
    const DiffReport report = report_of(kLeft, kRight);
    bool done = false;
    left.pane().show(report.left_text, report.layout, [&done] { done = true; });
    EXPECT_TRUE(no_band(paint));
    run_until(done);
    ASSERT_TRUE(done);
    EXPECT_TRUE(no_band(paint));
    EXPECT_EQ(left.row(14), "#FFEC9E");
    left.pane().set_band(14, 16);
    ASSERT_FALSE(no_band(paint));
    left.pane().clear();
    EXPECT_TRUE(no_band(paint));
}

TEST_F(DiffPaneBandTest, TheBandColoursComeFromTheSchemeInUseNotFromTheBuiltInCopy) {
    ASSERT_NE(editor_scheme(false), nullptr);
    // Written again here: a suite that ran before in this process removed them with its folder.
    ASSERT_TRUE(vermilion::ui::write_scheme_files(vermilion::ui::scheme_folder()));
    const std::string file = vermilion::ui::scheme_folder() + "/vermilion-classic.xml";
    std::string text;
    {
        std::ifstream in(file, std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const std::size_t removed = text.find("#FF9494");
    ASSERT_NE(removed, std::string::npos);
    text.replace(removed, 7, "#123456");
    std::ofstream(file, std::ios::binary | std::ios::trunc) << text;
    GtkSourceStyleSchemeManager* manager = gtk_source_style_scheme_manager_get_default();
    gtk_source_style_scheme_manager_force_rescan(manager);
    {
        DiffPane pane(PaneSide::Left);
        pane.apply_look(look_of(false));
        EXPECT_EQ(hex(diff_text_view_paint(pane.view())
                          ->band[static_cast<std::size_t>(RowShade::Removed)]),
                  "#123456FF");
    }
    // The scheme file as the program writes it, for the tests after this one.
    ASSERT_TRUE(vermilion::ui::write_scheme_files(vermilion::ui::scheme_folder()));
    gtk_source_style_scheme_manager_force_rescan(manager);
}

// Counts the frames the pane's window paints.
void count_frame(GdkFrameClock*, gpointer data) {
    ++*static_cast<int*>(data);
}

TEST_F(DiffPaneBandTest, SettingTheBandAsksForARedraw) {
    Filled left(PaneSide::Left, false);
    ASSERT_EQ(left.row(14), "#FFEC9E");
    GdkFrameClock* clock = gtk_widget_get_frame_clock(left.pane().view());
    ASSERT_NE(clock, nullptr);
    int frames = 0;
    const gulong handler = g_signal_connect(clock, "paint", G_CALLBACK(count_frame), &frames);
    // Wait until the window has nothing left to paint: no frame for half a second.
    for (int tries = 0; tries < 20; ++tries) {
        frames = 0;
        diff_pixels::spin(500);
        if (frames == 0) {
            break;
        }
    }
    ASSERT_EQ(frames, 0);
    left.pane().set_band(14, 16);
    EXPECT_TRUE(diff_pixels::spin_until([&frames] { return frames > 0; }));
    g_signal_handler_disconnect(clock, handler);
}

} // namespace
