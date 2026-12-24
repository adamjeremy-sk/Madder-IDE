// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the Settings window with the program's stylesheet on a real display (the tests skip
// without one): every drop-down, number box and button on its tabs is as tall as the Theme
// drop-down, and every control in the second column starts at the same x on every tab (M2.8).

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/editor_settings.h"
#include "test_resource.h"
#include "ui/settings_page.h"
#include "ui/settings_page_appearance.h"
#include "ui/settings_page_editor.h"
#include "ui/settings_page_files.h"
#include "ui/settings_window.h"
#include "ui/style.h"

namespace {

using vermilion::ui::AppearancePage;
using vermilion::ui::EditorSettingsPage;
using vermilion::ui::FilesSettingsPage;
using vermilion::ui::SettingsPage;
using vermilion::ui::SettingsWindow;
using vermilion::ui::Style;

bool g_display = false;
std::unique_ptr<Style> g_style; // the program's stylesheet on the display, for every test

// Runs the main loop until `done()` is true, for at most ten seconds; returns `done()`. A busy
// machine can take long to map a window, so the tests wait for what they need.
template <typename Done>
bool spin_until(Done done) {
    const gint64 end = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
    }
    return done();
}

// The height of `widget` on the screen: its frame and padding included, its margin not.
float height_of(GtkWidget* widget) {
    graphene_rect_t bounds;
    if (!gtk_widget_compute_bounds(widget, widget, &bounds)) {
        return -1.0F;
    }
    return bounds.size.height;
}

// The controls under `widget` that are on the screen: drop-downs, number boxes, font buttons and
// buttons (a check box is none of these), the parts inside them included.
void collect_controls(GtkWidget* widget, std::vector<GtkWidget*>& out) {
    if (!gtk_widget_get_mapped(widget)) {
        return;
    }
    if (GTK_IS_DROP_DOWN(widget) || GTK_IS_SPIN_BUTTON(widget) ||
        GTK_IS_FONT_DIALOG_BUTTON(widget) || GTK_IS_BUTTON(widget)) {
        out.push_back(widget);
    }
    for (GtkWidget* child = gtk_widget_get_first_child(widget); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        collect_controls(child, out);
    }
}

// The buttons inside a number box: its - and +.
std::vector<GtkWidget*> buttons_of(GtkWidget* spin) {
    std::vector<GtkWidget*> buttons;
    for (GtkWidget* child = gtk_widget_get_first_child(spin); child != nullptr;
         child = gtk_widget_get_next_sibling(child)) {
        if (GTK_IS_BUTTON(child)) {
            buttons.push_back(child);
        }
    }
    return buttons;
}

class SettingsLookTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        g_display = gtk_init_check();
        test_resource::register_once();
        if (g_display) {
            g_style = Style::install(vermilion::Theme::ClassicLight);
        }
    }

    static void TearDownTestSuite() { g_style.reset(); }

    // The window as the program builds it, with its three tabs, shown.
    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        ASSERT_NE(g_style, nullptr) << "the stylesheet did not load";
        parent_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        SettingsWindow::Host host;
        host.current = [] { return vermilion::default_settings(); };
        window_ = std::make_unique<SettingsWindow>(parent_, std::move(host));
        auto appearance = std::make_unique<AppearancePage>();
        auto editor = std::make_unique<EditorSettingsPage>();
        auto files = std::make_unique<FilesSettingsPage>();
        appearance_ = appearance.get(); // borrowed; the window owns the pages
        editor_ = editor.get();
        files_ = files.get();
        window_->add_page("Appearance", std::move(appearance));
        window_->add_page("Editor", std::move(editor));
        window_->add_page("Files", std::move(files));
        window_->open();
    }

    void TearDown() override {
        window_.reset();
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
    }

    // Makes the tab of `page` the current one and waits until each of `widgets` is on the screen
    // with a size; returns whether they got there.
    static bool show(SettingsPage* page, const std::vector<GtkWidget*>& widgets) {
        GtkWidget* notebook = gtk_widget_get_ancestor(page->widget(), GTK_TYPE_NOTEBOOK);
        if (notebook == nullptr) {
            return false;
        }
        gtk_notebook_set_current_page(
            GTK_NOTEBOOK(notebook), gtk_notebook_page_num(GTK_NOTEBOOK(notebook), page->widget()));
        return spin_until([&widgets] {
            for (GtkWidget* widget : widgets) {
                if (!gtk_widget_get_mapped(widget) || gtk_widget_get_height(widget) <= 0) {
                    return false;
                }
            }
            return true;
        });
    }

    // The height of the Theme drop-down, with the Appearance tab shown.
    float drop_down_height() const {
        if (!show(appearance_, {appearance_->colour_dropdown()})) {
            return -1.0F;
        }
        return height_of(appearance_->colour_dropdown());
    }

    GtkWindow* parent_ = nullptr;
    std::unique_ptr<SettingsWindow> window_;
    AppearancePage* appearance_ = nullptr;
    EditorSettingsPage* editor_ = nullptr;
    FilesSettingsPage* files_ = nullptr;
};

TEST_F(SettingsLookTest, TheNumberBoxesAndTheirButtonsAreAsTallAsADropDown) {
    const float tall = drop_down_height();
    ASSERT_GT(tall, 0.0F);
    struct Box {
        SettingsPage* page;
        GtkWidget* spin;
    };
    for (const Box& box :
         {Box{appearance_, appearance_->width_spin()}, Box{appearance_, appearance_->height_spin()},
          Box{files_, files_->limit_spin()}}) {
        const std::vector<GtkWidget*> buttons = buttons_of(box.spin);
        ASSERT_EQ(buttons.size(), 2u);
        ASSERT_TRUE(show(box.page, {box.spin, buttons[0], buttons[1]}));
        EXPECT_FLOAT_EQ(height_of(box.spin), tall);
        EXPECT_FLOAT_EQ(height_of(buttons[0]), tall);
        EXPECT_FLOAT_EQ(height_of(buttons[1]), tall);
    }
}

TEST_F(SettingsLookTest, EveryControlOnEveryTabIsAsTallAsTheThemeDropDown) {
    const float tall = drop_down_height();
    ASSERT_GT(tall, 0.0F);
    for (SettingsPage* page : std::vector<SettingsPage*>{appearance_, editor_, files_}) {
        ASSERT_TRUE(show(page, {page->widget()}));
        std::vector<GtkWidget*> controls;
        collect_controls(page->widget(), controls);
        EXPECT_FALSE(controls.empty());
        for (GtkWidget* control : controls) {
            SCOPED_TRACE(std::string(G_OBJECT_TYPE_NAME(control)));
            EXPECT_FLOAT_EQ(height_of(control), tall);
        }
    }
}

// The standard look keeps the sizes of the classic one (LB-44): its own controls are of one height
// too.
TEST_F(SettingsLookTest, TheStandardLookHasControlsOfOneHeightToo) {
    ASSERT_TRUE(g_style->set_theme(vermilion::Theme::StandardLight));
    const float tall = drop_down_height();
    EXPECT_GT(tall, 0.0F);
    for (SettingsPage* page : std::vector<SettingsPage*>{appearance_, editor_, files_}) {
        EXPECT_TRUE(show(page, {page->widget()}));
        std::vector<GtkWidget*> controls;
        collect_controls(page->widget(), controls);
        EXPECT_FALSE(controls.empty());
        for (GtkWidget* control : controls) {
            if (GTK_IS_SPIN_BUTTON(gtk_widget_get_parent(control))) {
                continue; // the buttons of a number box are drawn inside its one-pixel border here
            }
            SCOPED_TRACE(std::string(G_OBJECT_TYPE_NAME(control)));
            EXPECT_FLOAT_EQ(height_of(control), tall);
        }
    }
    EXPECT_TRUE(g_style->set_theme(vermilion::Theme::ClassicLight));
}

TEST_F(SettingsLookTest, EveryControlStartsAtTheSameXOnEveryTab) {
    std::vector<float> xs;
    for (SettingsPage* page : std::vector<SettingsPage*>{appearance_, editor_, files_}) {
        ASSERT_TRUE(show(page, {page->widget()}));
        GtkGrid* grid = GTK_GRID(page->widget());
        ASSERT_FALSE(page->left_cells().empty());
        for (GtkWidget* left : page->left_cells()) {
            int column = -1;
            int row = -1;
            int width = 0;
            int height = 0;
            gtk_grid_query_child(grid, left, &column, &row, &width, &height);
            GtkWidget* control = gtk_grid_get_child_at(grid, 1, row); // borrowed
            ASSERT_NE(control, nullptr);
            const graphene_point_t origin = GRAPHENE_POINT_INIT(0.0F, 0.0F);
            graphene_point_t at;
            ASSERT_TRUE(gtk_widget_compute_point(control, page->widget(), &origin, &at));
            xs.push_back(at.x);
        }
    }
    ASSERT_EQ(xs.size(), 9u); // Indent with and the Language row of the Editor tab too
    for (float x : xs) {
        EXPECT_FLOAT_EQ(x, xs.front());
    }
}

} // namespace
