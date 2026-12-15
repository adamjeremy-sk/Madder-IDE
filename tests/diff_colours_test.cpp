// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff row colours: the style names, the built-in colours (equal to the scheme
// files') and the lookup in schemes with and without the styles, and the colour of the marker
// text. They need no display.

#include "ui/diff_colours.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtksourceview/gtksource.h>

#include <array>
#include <cstddef>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <system_error>

#include "core/diff_fill.h"
#include "test_resource.h"
#include "ui/editor_scheme.h"

namespace {

namespace fs = std::filesystem;
using vermilion::kRowShadeCount;
using vermilion::RowShade;
using vermilion::ui::diff_band_colours;
using vermilion::ui::diff_band_fallback;
using vermilion::ui::diff_band_style;
using vermilion::ui::diff_marker_text_colour;
using vermilion::ui::diff_marker_text_fallback;
using vermilion::ui::diff_shade_colour;
using vermilion::ui::diff_shade_colours;
using vermilion::ui::diff_shade_fallback;
using vermilion::ui::diff_shade_style;
using vermilion::ui::editor_scheme;

// The five shades that have a colour.
constexpr std::array<RowShade, 5> kShades = {RowShade::Removed, RowShade::Added, RowShade::Changed,
                                             RowShade::Filler, RowShade::Marker};

// The four shades that have a band colour: a change has no Same and no Marker rows.
constexpr std::array<RowShade, 4> kBandShades = {RowShade::Removed, RowShade::Added,
                                                 RowShade::Changed, RowShade::Filler};

// A test scheme: removed and marker set a line background (marker a text colour too), added sets
// only a text background, changed and filler have no style. Its child sets changed and a marker
// style without a text colour, and takes the rest from it.
constexpr char kTestScheme[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<style-scheme id="vermilion-diff-test" name="Diff test" parent-scheme="classic" version="1.0">
  <style name="vermilion:diff-removed" line-background="#123456"/>
  <style name="vermilion:diff-added" background="#ABCDEF"/>
  <style name="vermilion:diff-marker" line-background="#654321" foreground="#13579B"/>
</style-scheme>
)";
constexpr char kChildScheme[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<style-scheme id="vermilion-diff-test-child" name="Diff test child"
              parent-scheme="vermilion-diff-test" version="1.0">
  <style name="vermilion:diff-changed" line-background="#0F0F0F"/>
  <style name="vermilion:diff-marker" line-background="#111111"/>
</style-scheme>
)";
// A band test scheme over the test scheme: the band of removed sets a line background, the band of
// added sets only a text background, the bands of changed and filler have no style.
constexpr char kBandScheme[] = R"(<?xml version="1.0" encoding="UTF-8"?>
<style-scheme id="vermilion-diff-test-band" name="Diff test band"
              parent-scheme="vermilion-diff-test" version="1.0">
  <style name="vermilion:diff-current-removed" line-background="#224466"/>
  <style name="vermilion:diff-current-added" background="#ABCDEF"/>
</style-scheme>
)";

// The test's own folder: XDG_CACHE_HOME points into it before GLib is asked for the cache folder
// (so the scheme files never go into the real cache), and the test schemes are written there.
std::string& root() {
    static std::string folder;
    return folder;
}

class DiffColoursTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-colours-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        ASSERT_TRUE(static_cast<bool>(folder));
        root() = folder.get();
        g_setenv("XDG_CACHE_HOME", (root() + "/cache").c_str(), TRUE);
        gtk_source_init();
        test_resource::register_once();
        const std::string schemes = root() + "/schemes";
        fs::create_directories(schemes);
        std::ofstream(schemes + "/vermilion-diff-test.xml") << kTestScheme;
        std::ofstream(schemes + "/vermilion-diff-test-child.xml") << kChildScheme;
        std::ofstream(schemes + "/vermilion-diff-test-band.xml") << kBandScheme;
        gtk_source_style_scheme_manager_append_search_path(
            gtk_source_style_scheme_manager_get_default(), schemes.c_str());
    }

    static void TearDownTestSuite() {
        std::error_code error;
        fs::remove_all(root(), error);
    }
};

GtkSourceStyleScheme* scheme(const char* id) {
    return gtk_source_style_scheme_manager_get_scheme(gtk_source_style_scheme_manager_get_default(),
                                                      id); // borrowed
}

// "#RRGGBBAA" of `colour`, each part rounded to a byte, so a failure shows the colour.
std::string hex(const GdkRGBA& colour) {
    const auto part = [](float value) { return static_cast<int>(value * 255.0F + 0.5F); };
    char text[16];
    std::snprintf(text, sizeof text, "#%02X%02X%02X%02X", part(colour.red), part(colour.green),
                  part(colour.blue), part(colour.alpha));
    return text;
}

// The line background that the scheme's style sets, parsed; "(no style)" when the scheme has no
// such style and "(not set)" when the style sets no line background.
std::string line_background(GtkSourceStyleScheme* in, const char* style_id) {
    GtkSourceStyle* style = gtk_source_style_scheme_get_style(in, style_id); // borrowed
    if (style == nullptr) {
        return "(no style)";
    }
    gboolean is_set = FALSE;
    gchar* raw = nullptr;
    g_object_get(style, "line-background-set", &is_set, "line-background", &raw, nullptr);
    std::unique_ptr<gchar, decltype(&g_free)> text(raw, &g_free);
    GdkRGBA colour{};
    if (is_set == FALSE || !text || !gdk_rgba_parse(&colour, text.get())) {
        return "(not set)";
    }
    return hex(colour);
}

// The text colour that the scheme's style sets, parsed; "(no style)" when the scheme has no such
// style and "(not set)" when the style sets no text colour.
std::string foreground(GtkSourceStyleScheme* in, const char* style_id) {
    GtkSourceStyle* style = gtk_source_style_scheme_get_style(in, style_id); // borrowed
    if (style == nullptr) {
        return "(no style)";
    }
    gboolean is_set = FALSE;
    gchar* raw = nullptr;
    g_object_get(style, "foreground-set", &is_set, "foreground", &raw, nullptr);
    std::unique_ptr<gchar, decltype(&g_free)> text(raw, &g_free);
    GdkRGBA colour{};
    if (is_set == FALSE || !text || !gdk_rgba_parse(&colour, text.get())) {
        return "(not set)";
    }
    return hex(colour);
}

TEST_F(DiffColoursTest, TheStyleNamesAreThoseOfTheSchemeFiles) {
    EXPECT_STREQ(diff_shade_style(RowShade::Removed), "vermilion:diff-removed");
    EXPECT_STREQ(diff_shade_style(RowShade::Added), "vermilion:diff-added");
    EXPECT_STREQ(diff_shade_style(RowShade::Changed), "vermilion:diff-changed");
    EXPECT_STREQ(diff_shade_style(RowShade::Filler), "vermilion:diff-filler");
    EXPECT_STREQ(diff_shade_style(RowShade::Marker), "vermilion:diff-marker");
    EXPECT_EQ(diff_shade_style(RowShade::None), nullptr);
}

TEST_F(DiffColoursTest, TheBuiltInColoursAreTheChosenOnes) {
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Removed, false)), "#FFC8C8FF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Added, false)), "#C8F0C8FF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Changed, false)), "#FFEC9EFF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Filler, false)), "#E2E2E2FF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Marker, false)), "#CFCFCFFF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Removed, true)), "#662B2BFF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Added, true)), "#245A2EFF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Changed, true)), "#5A4F1AFF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Filler, true)), "#2C2C2CFF");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::Marker, true)), "#3C3C3CFF");
}

TEST_F(DiffColoursTest, TheBuiltInColoursEqualTheSchemeFiles) {
    for (const bool dark : {false, true}) {
        GtkSourceStyleScheme* in_use = editor_scheme(dark);
        ASSERT_NE(in_use, nullptr);
        ASSERT_STREQ(gtk_source_style_scheme_get_id(in_use),
                     dark ? "vermilion-classic-dark" : "vermilion-classic");
        for (const RowShade shade : kShades) {
            const GdkRGBA built_in = diff_shade_fallback(shade, dark);
            EXPECT_EQ(line_background(in_use, diff_shade_style(shade)), hex(built_in))
                << diff_shade_style(shade) << (dark ? " dark" : " light");
            const GdkRGBA from_scheme = diff_shade_colour(in_use, shade, dark);
            EXPECT_TRUE(gdk_rgba_equal(&from_scheme, &built_in)) << diff_shade_style(shade);
        }
    }
}

TEST_F(DiffColoursTest, TheClassicParentsHaveNoDiffStylesSoTheBuiltInColoursAreUsed) {
    for (const bool dark : {false, true}) {
        GtkSourceStyleScheme* parent = scheme(dark ? "classic-dark" : "classic");
        ASSERT_NE(parent, nullptr);
        for (const RowShade shade : kShades) {
            EXPECT_EQ(line_background(parent, diff_shade_style(shade)), "(no style)");
            EXPECT_EQ(hex(diff_shade_colour(parent, shade, dark)),
                      hex(diff_shade_fallback(shade, dark)));
        }
    }
}

TEST_F(DiffColoursTest, NoneIsClear) {
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::None, false)), "#00000000");
    EXPECT_EQ(hex(diff_shade_fallback(RowShade::None, true)), "#00000000");
    EXPECT_EQ(hex(diff_shade_colour(scheme("vermilion-diff-test"), RowShade::None, false)),
              "#00000000");
    EXPECT_EQ(hex(diff_shade_colour(nullptr, RowShade::None, true)), "#00000000");
}

TEST_F(DiffColoursTest, AStyleThatSetsALineBackgroundGivesItsColourInBothModes) {
    GtkSourceStyleScheme* test = scheme("vermilion-diff-test");
    ASSERT_NE(test, nullptr);
    for (const bool dark : {false, true}) {
        EXPECT_EQ(hex(diff_shade_colour(test, RowShade::Removed, dark)), "#123456FF");
        EXPECT_EQ(hex(diff_shade_colour(test, RowShade::Marker, dark)), "#654321FF");
    }
}

TEST_F(DiffColoursTest, AMissingStyleOrOneWithoutALineBackgroundGivesTheBuiltInColour) {
    GtkSourceStyleScheme* test = scheme("vermilion-diff-test");
    ASSERT_NE(test, nullptr);
    ASSERT_EQ(line_background(test, "vermilion:diff-added"), "(not set)");
    ASSERT_EQ(line_background(test, "vermilion:diff-changed"), "(no style)");
    for (const bool dark : {false, true}) {
        for (const RowShade shade : {RowShade::Added, RowShade::Changed, RowShade::Filler}) {
            EXPECT_EQ(hex(diff_shade_colour(test, shade, dark)),
                      hex(diff_shade_fallback(shade, dark)))
                << diff_shade_style(shade) << (dark ? " dark" : " light");
        }
    }
}

TEST_F(DiffColoursTest, AStyleOfAParentSchemeCounts) {
    GtkSourceStyleScheme* child = scheme("vermilion-diff-test-child");
    ASSERT_NE(child, nullptr);
    EXPECT_EQ(hex(diff_shade_colour(child, RowShade::Changed, false)), "#0F0F0FFF");
    EXPECT_EQ(hex(diff_shade_colour(child, RowShade::Removed, false)), "#123456FF");
    EXPECT_EQ(hex(diff_shade_colour(child, RowShade::Added, true)),
              hex(diff_shade_fallback(RowShade::Added, true)));
}

TEST_F(DiffColoursTest, WithoutASchemeEveryColourIsBuiltIn) {
    for (const bool dark : {false, true}) {
        for (const RowShade shade : kShades) {
            EXPECT_EQ(hex(diff_shade_colour(nullptr, shade, dark)),
                      hex(diff_shade_fallback(shade, dark)));
        }
    }
}

TEST_F(DiffColoursTest, TheColoursOfAPaintAreIndexedByTheShade) {
    const std::array<GdkRGBA, kRowShadeCount> test =
        diff_shade_colours(scheme("vermilion-diff-test"), false);
    EXPECT_EQ(hex(test[static_cast<std::size_t>(RowShade::None)]), "#00000000");
    EXPECT_EQ(hex(test[static_cast<std::size_t>(RowShade::Removed)]), "#123456FF");
    EXPECT_EQ(hex(test[static_cast<std::size_t>(RowShade::Added)]), "#C8F0C8FF");
    EXPECT_EQ(hex(test[static_cast<std::size_t>(RowShade::Changed)]), "#FFEC9EFF");
    EXPECT_EQ(hex(test[static_cast<std::size_t>(RowShade::Filler)]), "#E2E2E2FF");
    EXPECT_EQ(hex(test[static_cast<std::size_t>(RowShade::Marker)]), "#654321FF");
    const std::array<GdkRGBA, kRowShadeCount> dark = diff_shade_colours(editor_scheme(true), true);
    EXPECT_EQ(hex(dark[static_cast<std::size_t>(RowShade::None)]), "#00000000");
    EXPECT_EQ(hex(dark[static_cast<std::size_t>(RowShade::Removed)]), "#662B2BFF");
    EXPECT_EQ(hex(dark[static_cast<std::size_t>(RowShade::Added)]), "#245A2EFF");
    EXPECT_EQ(hex(dark[static_cast<std::size_t>(RowShade::Changed)]), "#5A4F1AFF");
    EXPECT_EQ(hex(dark[static_cast<std::size_t>(RowShade::Filler)]), "#2C2C2CFF");
    EXPECT_EQ(hex(dark[static_cast<std::size_t>(RowShade::Marker)]), "#3C3C3CFF");
}

TEST_F(DiffColoursTest, TheBandStyleNamesAreThoseOfTheSchemeFiles) {
    EXPECT_STREQ(diff_band_style(RowShade::Removed), "vermilion:diff-current-removed");
    EXPECT_STREQ(diff_band_style(RowShade::Added), "vermilion:diff-current-added");
    EXPECT_STREQ(diff_band_style(RowShade::Changed), "vermilion:diff-current-changed");
    EXPECT_STREQ(diff_band_style(RowShade::Filler), "vermilion:diff-current-filler");
    EXPECT_EQ(diff_band_style(RowShade::Marker), nullptr);
    EXPECT_EQ(diff_band_style(RowShade::None), nullptr);
}

TEST_F(DiffColoursTest, TheBuiltInBandColoursAreTheChosenOnes) {
    EXPECT_EQ(hex(diff_band_fallback(RowShade::Removed, false)), "#FF9494FF");
    EXPECT_EQ(hex(diff_band_fallback(RowShade::Added, false)), "#8CDC8CFF");
    EXPECT_EQ(hex(diff_band_fallback(RowShade::Changed, false)), "#FFD84DFF");
    EXPECT_EQ(hex(diff_band_fallback(RowShade::Filler, false)), "#CACACAFF");
    EXPECT_EQ(hex(diff_band_fallback(RowShade::Removed, true)), "#993939FF");
    EXPECT_EQ(hex(diff_band_fallback(RowShade::Added, true)), "#318040FF");
    EXPECT_EQ(hex(diff_band_fallback(RowShade::Changed, true)), "#85731FFF");
    EXPECT_EQ(hex(diff_band_fallback(RowShade::Filler, true)), "#3C3C3CFF");
    for (const bool dark : {false, true}) {
        EXPECT_EQ(hex(diff_band_fallback(RowShade::None, dark)), "#00000000");
        EXPECT_EQ(hex(diff_band_fallback(RowShade::Marker, dark)), "#00000000");
    }
}

TEST_F(DiffColoursTest, TheBuiltInBandColoursEqualTheSchemeFiles) {
    for (const bool dark : {false, true}) {
        GtkSourceStyleScheme* in_use = editor_scheme(dark);
        ASSERT_NE(in_use, nullptr);
        const std::array<GdkRGBA, kRowShadeCount> band = diff_band_colours(in_use, dark);
        for (const RowShade shade : kBandShades) {
            const std::string built_in = hex(diff_band_fallback(shade, dark));
            EXPECT_EQ(line_background(in_use, diff_band_style(shade)), built_in)
                << diff_band_style(shade) << (dark ? " dark" : " light");
            EXPECT_EQ(hex(band[static_cast<std::size_t>(shade)]), built_in)
                << diff_band_style(shade);
        }
    }
}

TEST_F(DiffColoursTest, TheBandColoursOfASchemeAreItsBandStylesNotItsRowStyles) {
    GtkSourceStyleScheme* band_scheme = scheme("vermilion-diff-test-band");
    ASSERT_NE(band_scheme, nullptr);
    // The parent sets the row colours of removed and marker; they are not the band's.
    ASSERT_EQ(hex(diff_shade_colour(band_scheme, RowShade::Removed, false)), "#123456FF");
    for (const bool dark : {false, true}) {
        const std::array<GdkRGBA, kRowShadeCount> band = diff_band_colours(band_scheme, dark);
        EXPECT_EQ(hex(band[static_cast<std::size_t>(RowShade::Removed)]), "#224466FF");
        for (const RowShade shade : {RowShade::Added, RowShade::Changed, RowShade::Filler}) {
            EXPECT_EQ(hex(band[static_cast<std::size_t>(shade)]),
                      hex(diff_band_fallback(shade, dark)))
                << diff_band_style(shade) << (dark ? " dark" : " light");
        }
        EXPECT_EQ(hex(band[static_cast<std::size_t>(RowShade::None)]), "#00000000");
        EXPECT_EQ(hex(band[static_cast<std::size_t>(RowShade::Marker)]), "#00000000");
    }
}

TEST_F(DiffColoursTest, WithoutBandStylesOrASchemeTheBandIsBuiltIn) {
    for (const bool dark : {false, true}) {
        GtkSourceStyleScheme* parent = scheme(dark ? "classic-dark" : "classic");
        ASSERT_NE(parent, nullptr);
        for (GtkSourceStyleScheme* from : {parent, static_cast<GtkSourceStyleScheme*>(nullptr)}) {
            const std::array<GdkRGBA, kRowShadeCount> band = diff_band_colours(from, dark);
            for (const RowShade shade : kBandShades) {
                EXPECT_EQ(hex(band[static_cast<std::size_t>(shade)]),
                          hex(diff_band_fallback(shade, dark)));
            }
        }
    }
    // The real scheme has a marker row colour, but the band has none.
    const std::array<GdkRGBA, kRowShadeCount> light =
        diff_band_colours(editor_scheme(false), false);
    EXPECT_EQ(hex(light[static_cast<std::size_t>(RowShade::Marker)]), "#00000000");
    EXPECT_EQ(hex(light[static_cast<std::size_t>(RowShade::None)]), "#00000000");
}

TEST_F(DiffColoursTest, TheBuiltInMarkerTextColoursAreTheChosenOnes) {
    EXPECT_EQ(hex(diff_marker_text_fallback(false)), "#505050FF");
    EXPECT_EQ(hex(diff_marker_text_fallback(true)), "#B4B4B4FF");
}

TEST_F(DiffColoursTest, TheBuiltInMarkerTextColoursEqualTheSchemeFiles) {
    for (const bool dark : {false, true}) {
        GtkSourceStyleScheme* in_use = editor_scheme(dark);
        ASSERT_NE(in_use, nullptr);
        const std::string built_in = hex(diff_marker_text_fallback(dark));
        EXPECT_EQ(foreground(in_use, "vermilion:diff-marker"), built_in)
            << (dark ? "dark" : "light");
        EXPECT_EQ(hex(diff_marker_text_colour(in_use, dark)), built_in);
    }
}

TEST_F(DiffColoursTest, AMarkerStyleWithATextColourGivesItInBothModes) {
    GtkSourceStyleScheme* test = scheme("vermilion-diff-test");
    ASSERT_NE(test, nullptr);
    for (const bool dark : {false, true}) {
        EXPECT_EQ(hex(diff_marker_text_colour(test, dark)), "#13579BFF");
    }
    // The band scheme has no marker style of its own: it takes its parent's.
    EXPECT_EQ(hex(diff_marker_text_colour(scheme("vermilion-diff-test-band"), false)), "#13579BFF");
}

TEST_F(DiffColoursTest, WithoutAMarkerTextColourTheTextIsBuiltIn) {
    GtkSourceStyleScheme* child = scheme("vermilion-diff-test-child");
    ASSERT_NE(child, nullptr);
    ASSERT_EQ(foreground(child, "vermilion:diff-marker"), "(not set)");
    for (const bool dark : {false, true}) {
        const std::string built_in = hex(diff_marker_text_fallback(dark));
        EXPECT_EQ(hex(diff_marker_text_colour(child, dark)), built_in);
        EXPECT_EQ(hex(diff_marker_text_colour(scheme(dark ? "classic-dark" : "classic"), dark)),
                  built_in);
        EXPECT_EQ(hex(diff_marker_text_colour(nullptr, dark)), built_in);
    }
}

} // namespace
