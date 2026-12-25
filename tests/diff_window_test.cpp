// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff window on a real display (the tests skip without one): what kind of window it
// is, its bar, Previous Change and Next Change with their keys, Refresh and F5, the fold button and
// F4, Find and Ctrl+F, Escape and closing, and its opening size.

#include "ui/diff_window.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/diff_job.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_app.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"
#include "ui/search_controller.h"
#include "ui/search_session.h"

namespace {

using diff_pane_harness::report_of;
using diff_pane_harness::run_until;
using diff_pixels::spin;
using diff_pixels::spin_until;
using vermilion::gtkx::ObjectPtr;
using vermilion::ui::DiffWindow;
using vermilion::ui::kDiffOpenColumns;
using vermilion::ui::kDiffOpenLines;

bool g_display = false;

// The keys that `app` has for `action`, as GTK spells them.
std::vector<std::string> keys_of(GtkApplication* app, const char* action) {
    std::unique_ptr<char*, void (*)(char**)> accels(
        gtk_application_get_accels_for_action(app, action), &g_strfreev);
    std::vector<std::string> keys;
    for (char** key = accels.get(); key != nullptr && *key != nullptr; ++key) {
        keys.emplace_back(*key);
    }
    return keys;
}

class DiffWindowTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        test_app::name_program();
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            // A small font in the panes, so the window opens far smaller than any screen: a
            // window manager makes a window that does not fit smaller than it asked to be.
            auto small = ObjectPtr<GtkCssProvider>::adopt(gtk_css_provider_new());
            gtk_css_provider_load_from_string(
                small.get(), "textview.vm-editor { font-family: monospace; font-size: 7px; }");
            gtk_style_context_add_provider_for_display(gdk_display_get_default(),
                                                       GTK_STYLE_PROVIDER(small.get()),
                                                       GTK_STYLE_PROVIDER_PRIORITY_USER);
        }
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        // All the tests of the process share one application (test_app.h).
        static GtkApplication* const app =
            test_app::registered("io.github.adamjeremy_sk.VermilionDiffWindowTest");
        app_ = app;
        ASSERT_NE(app_, nullptr);
        parent_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
    }

    void TearDown() override {
        close_diff();
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
    }

    // A diff window over `parent`, its "destroy" watched; Refresh counts in `refreshes_`.
    void open(GtkWindow* parent) {
        DiffWindow::Host host;
        host.refresh = [this] { ++refreshes_; };
        diff_ = std::make_unique<DiffWindow>(app_, parent, std::move(host));
        destroyed_ = false;
        destroy_signal_ = vermilion::gtkx::connect<void(GtkWidget*)>(
            GTK_WIDGET(diff_->window()), "destroy", [this](GtkWidget*) { destroyed_ = true; });
    }

    // What the owner does: the object goes, and the window too when it is still there.
    void close_diff() {
        if (diff_ == nullptr) {
            return;
        }
        GtkWindow* window = diff_->window();
        const bool gone = destroyed_;
        destroy_signal_.disconnect();
        diff_.reset();
        if (!gone) {
            gtk_window_destroy(window);
        }
    }

    // The bar: the first row of the window.
    GtkWidget* bar() { return gtk_widget_get_first_child(gtk_window_get_child(diff_->window())); }

    // Button `index` of the bar, from 0: Previous Change, Next Change, the three of the choices,
    // then kRefresh, kFold and kFind.
    static constexpr int kRefresh = 5;
    static constexpr int kFold = 6;
    static constexpr int kFind = 7;
    GtkWidget* bar_button(int index) {
        GtkWidget* button = gtk_widget_get_first_child(bar());
        for (int i = 0; i < index && button != nullptr; ++i) {
            button = gtk_widget_get_next_sibling(button);
        }
        return button;
    }

    // Shows `report` in the window's view and runs the main loop until both panes have their text.
    void show_all(const vermilion::DiffReport& report) {
        bool done = false;
        diff_->view().show(report, [&done] { done = true; });
        run_until(done);
        ASSERT_TRUE(done);
    }

    // Whether the window's action `name` (without "win.") is enabled.
    bool enabled(const char* name) {
        return g_action_group_get_action_enabled(G_ACTION_GROUP(diff_->window()), name) != FALSE;
    }

    // Previous Change and Next Change, their actions and their buttons, are enabled exactly when
    // `on`; Refresh always is. `when` names the moment in a failure.
    void expect_moves(bool on, const char* when) {
        SCOPED_TRACE(when);
        EXPECT_EQ(enabled("previous-change"), on);
        EXPECT_EQ(enabled("next-change"), on);
        EXPECT_EQ(gtk_widget_get_sensitive(bar_button(0)) != FALSE, on);
        EXPECT_EQ(gtk_widget_get_sensitive(bar_button(1)) != FALSE, on);
        EXPECT_TRUE(enabled("refresh"));
        EXPECT_TRUE(gtk_widget_get_sensitive(bar_button(kRefresh)));
    }

    // The fold button and its action are enabled exactly when `on`, and the button names Fold
    // Unchanged when `shown`, else Show All. `when` names the moment in a failure.
    void expect_fold_button(bool on, bool shown, const char* when) {
        SCOPED_TRACE(when);
        EXPECT_EQ(enabled("toggle-folds"), on);
        EXPECT_EQ(gtk_widget_get_sensitive(bar_button(kFold)) != FALSE, on);
        EXPECT_STREQ(gtk_button_get_label(GTK_BUTTON(bar_button(kFold))),
                     shown ? "Fold Unchanged" : "Show All");
        EXPECT_STREQ(gtk_widget_get_tooltip_text(bar_button(kFold)),
                     shown ? "Fold the unchanged lines (F4)" : "Show the unchanged lines (F4)");
    }

    void activate(const char* action) {
        ASSERT_TRUE(gtk_widget_activate_action(GTK_WIDGET(diff_->window()), action, nullptr));
    }

    GtkApplication* app_ = nullptr; // the shared application, borrowed
    GtkWindow* parent_ = nullptr;
    std::unique_ptr<DiffWindow> diff_;
    bool destroyed_ = false;
    int refreshes_ = 0;
    vermilion::gtkx::SignalConnection destroy_signal_;
};

TEST_F(DiffWindowTest, ItIsAHiddenNonModalWindowOfTheApplicationOverItsParent) {
    open(parent_);
    GtkWindow* window = diff_->window();
    EXPECT_EQ(std::string(gtk_window_get_title(window)),
              std::string(test_app::kProgramName) + " Compare");
    EXPECT_EQ(gtk_window_get_application(window), app_);
    ASSERT_TRUE(GTK_IS_APPLICATION_WINDOW(window));
    EXPECT_FALSE(gtk_application_window_get_show_menubar(GTK_APPLICATION_WINDOW(window)));
    EXPECT_FALSE(gtk_widget_get_visible(GTK_WIDGET(window)));
    EXPECT_FALSE(gtk_window_get_modal(window));
    EXPECT_EQ(gtk_window_get_transient_for(window), parent_);
    EXPECT_TRUE(gtk_window_get_destroy_with_parent(window));
    EXPECT_FALSE(gtk_window_get_hide_on_close(window));
    EXPECT_TRUE(gtk_widget_has_css_class(GTK_WIDGET(window), "vm-main"));
    EXPECT_TRUE(gtk_widget_has_css_class(GTK_WIDGET(window), "vm-diff"));
    diff_->present();
    EXPECT_TRUE(gtk_widget_get_visible(GTK_WIDGET(window)));
}

// The label, the action and the tooltip of each button of the bar, in order.
struct BarButton {
    const char* label;
    const char* action;
    const char* tooltip;
};

const BarButton kBarButtons[] = {
    {"Previous Change", "win.previous-change", "Previous change (Shift+F3)"},
    {"Next Change", "win.next-change", "Next change (F3)"},
    {"Refresh", "win.refresh", "Compare again (F5)"},
    {"Show All", "win.toggle-folds", "Show the unchanged lines (F4)"},
    {"Find", "win.find", "Find text in a pane (Ctrl+F)"},
};

// The three buttons of the choices are there too, hidden until the view offers choices.
TEST_F(DiffWindowTest, ItsChildIsTheBarWithItsFiveButtonsThenTheDiffView) {
    open(parent_);
    GtkWidget* root = gtk_window_get_child(diff_->window());
    ASSERT_TRUE(GTK_IS_BOX(root));
    EXPECT_EQ(gtk_widget_get_last_child(root), diff_->view().widget());
    EXPECT_EQ(gtk_widget_get_next_sibling(bar()), diff_->view().widget());
    EXPECT_TRUE(gtk_widget_has_css_class(bar(), "vm-diff-bar"));
    GtkWidget* button = gtk_widget_get_first_child(bar());
    for (const BarButton& want : kBarButtons) {
        while (button != nullptr && !gtk_widget_get_visible(button)) {
            button = gtk_widget_get_next_sibling(button);
        }
        ASSERT_TRUE(GTK_IS_BUTTON(button)) << want.label;
        EXPECT_STREQ(gtk_button_get_label(GTK_BUTTON(button)), want.label);
        EXPECT_STREQ(gtk_actionable_get_action_name(GTK_ACTIONABLE(button)), want.action);
        EXPECT_STREQ(gtk_widget_get_tooltip_text(button), want.tooltip);
        button = gtk_widget_get_next_sibling(button);
    }
    EXPECT_EQ(button, nullptr);
}

TEST_F(DiffWindowTest, RefreshComesFromTheButtonFiveAndTheAction) {
    open(parent_);
    EXPECT_EQ(keys_of(app_, "win.refresh"), std::vector<std::string>{"F5"});
    EXPECT_EQ(refreshes_, 0);
    g_signal_emit_by_name(bar_button(kRefresh), "clicked");
    EXPECT_EQ(refreshes_, 1);
    activate("win.refresh");
    EXPECT_EQ(refreshes_, 2);
    diff_->refresh();
    EXPECT_EQ(refreshes_, 3);
    EXPECT_FALSE(destroyed_);
}

// Eight lines against the same lines with lines 1, 4 and 8 changed: three changes.
vermilion::DiffReport three_changes() {
    return report_of("a\nb\nc\nd\ne\nf\ng\nh\n", "A\nb\nc\nD\ne\nf\ng\nH\n");
}

// A report that says the sides cannot be compared.
vermilion::DiffReport problem_report() {
    vermilion::DiffReport report;
    report.kind = vermilion::ReportKind::Problem;
    report.message = "Cannot compare.";
    return report;
}

TEST_F(DiffWindowTest, PreviousChangeIsShiftFThreeAndNextChangeIsFThree) {
    open(parent_);
    EXPECT_EQ(keys_of(app_, "win.previous-change"), std::vector<std::string>{"<Shift>F3"});
    EXPECT_EQ(keys_of(app_, "win.next-change"), std::vector<std::string>{"F3"});
}

TEST_F(DiffWindowTest, TakeBackIsControlZ) {
    open(parent_);
    EXPECT_EQ(keys_of(app_, "win.take-back"), std::vector<std::string>{"<Control>z"});
    // The choices have the letters underlined on their buttons, and no other keys: with two owners
    // of one key GTK would take turns between them.
    EXPECT_TRUE(keys_of(app_, "win.use-left").empty());
}

TEST_F(DiffWindowTest, TheButtonsAndTheActionsMoveThroughTheChanges) {
    open(parent_);
    vermilion::ui::DiffView& view = diff_->view();
    const vermilion::DiffReport report = three_changes();
    show_all(report);
    ASSERT_EQ(view.change_count(), 3U);
    EXPECT_EQ(view.current_change(), 0U);
    g_signal_emit_by_name(bar_button(1), "clicked");
    EXPECT_EQ(view.current_change(), 1U);
    activate("win.next-change");
    EXPECT_EQ(view.current_change(), 2U);
    view.next_change();
    EXPECT_EQ(view.current_change(), 0U);
    EXPECT_EQ(view.message(), vermilion::change_status(report, 0) + ". Wrapped to the top");
    g_signal_emit_by_name(bar_button(0), "clicked");
    EXPECT_EQ(view.current_change(), 2U);
    EXPECT_EQ(view.message(), vermilion::change_status(report, 2) + ". Wrapped to the bottom");
    activate("win.previous-change");
    EXPECT_EQ(view.current_change(), 1U);
    EXPECT_EQ(view.message(), vermilion::change_status(report, 1));
    EXPECT_EQ(refreshes_, 0);
}

TEST_F(DiffWindowTest, PreviousAndNextAreGreyedWhileTheViewHasNoChange) {
    open(parent_);
    expect_moves(false, "a new window");
    show_all(report_of("same\n", "same\n"));
    expect_moves(false, "identical texts");
    show_all(problem_report());
    expect_moves(false, "a problem");
    bool done = false;
    diff_->view().show(three_changes(), [&done] { done = true; });
    expect_moves(false, "while the panes fill");
    run_until(done);
    ASSERT_TRUE(done);
    expect_moves(true, "three changes");
    diff_->view().show_message("Comparing...");
    expect_moves(false, "a message");
    show_all(three_changes());
    expect_moves(true, "three changes again");
    diff_->view().show(report_of("same\n", "same\n"), {});
    expect_moves(false, "a new report, at once");
}

// 60 lines against the same lines with line 20 and line 40 changed: three folds.
vermilion::DiffReport three_folds() {
    std::string left;
    std::string right;
    for (int n = 0; n < 60; ++n) {
        left += "line " + std::to_string(n) + "\n";
        right += (n == 20 || n == 40 ? "changed " : "line ") + std::to_string(n) + "\n";
    }
    return report_of(left, right);
}

TEST_F(DiffWindowTest, TheFoldButtonAndFFourShowAllAndFoldAgain) {
    open(parent_);
    EXPECT_EQ(keys_of(app_, "win.toggle-folds"), std::vector<std::string>{"F4"});
    vermilion::ui::DiffView& view = diff_->view();
    show_all(three_folds());
    ASSERT_EQ(view.fold_count(), 3U);
    expect_fold_button(true, false, "folded");
    g_signal_emit_by_name(bar_button(kFold), "clicked");
    EXPECT_TRUE(view.folds_shown());
    expect_fold_button(true, true, "all shown");
    activate("win.toggle-folds");
    EXPECT_FALSE(view.folds_shown());
    expect_fold_button(true, false, "folded again");
    // One fold opened alone leaves the others folded: the button still shows all.
    view.open_fold(1);
    expect_fold_button(true, false, "one fold open");
    diff_->toggle_folds();
    EXPECT_TRUE(view.folds_shown());
    expect_fold_button(true, true, "all shown again");
    diff_->toggle_folds();
    EXPECT_FALSE(view.folds_shown());
    EXPECT_FALSE(view.left().fold_open(1)); // folded again, the one opened alone too
    expect_fold_button(true, false, "all folded");
    EXPECT_EQ(refreshes_, 0);
}

TEST_F(DiffWindowTest, TheFoldButtonIsGreyedWhileTheViewHasNoFolds) {
    open(parent_);
    expect_fold_button(false, false, "a new window");
    show_all(report_of("same\n", "same\n"));
    expect_fold_button(false, false, "identical texts");
    show_all(three_changes());
    expect_fold_button(false, false, "changes too close together for a fold");
    show_all(problem_report());
    expect_fold_button(false, false, "a problem");
    bool done = false;
    diff_->view().show(three_folds(), [&done] { done = true; });
    expect_fold_button(false, false, "while the panes fill");
    run_until(done);
    ASSERT_TRUE(done);
    expect_fold_button(true, false, "three folds");
    diff_->toggle_folds();
    expect_fold_button(true, true, "three folds shown");
    diff_->view().show_message("Comparing...");
    expect_fold_button(false, false, "a message");
    show_all(three_folds());
    diff_->toggle_folds();
    diff_->view().show(report_of("same\n", "same\n"), {});
    expect_fold_button(false, false, "a new report, at once");
    diff_->toggle_folds(); // without folds: nothing
    EXPECT_FALSE(diff_->view().folds_shown());
}

// The match count of the window's Find once its scan has ended; -2 without a buffer.
int find_count(DiffWindow& diff) {
    vermilion::ui::SearchController& search = diff.find().controller();
    spin_until([&search] { return search.session() == nullptr || search.session()->count() >= 0; });
    return search.session() != nullptr ? search.session()->count() : -2;
}

TEST_F(DiffWindowTest, FindIsControlFAndTheFindButton) {
    open(parent_);
    EXPECT_EQ(keys_of(app_, "win.find"), std::vector<std::string>{"<Control>f"});
    show_all(three_folds());
    EXPECT_FALSE(diff_->find().is_open());
    activate("win.find");
    ASSERT_TRUE(diff_->find().is_open());
    EXPECT_EQ(gtk_window_get_transient_for(diff_->find().find_window()->window()), diff_->window());
    diff_->find().find_window()->close();
    EXPECT_FALSE(diff_->find().is_open());
    g_signal_emit_by_name(bar_button(kFind), "clicked");
    EXPECT_TRUE(diff_->find().is_open());
    EXPECT_EQ(refreshes_, 0);
}

TEST_F(DiffWindowTest, EveryChangeOfTheFoldsReachesFindAndTheFoldButton) {
    open(parent_);
    show_all(three_folds());
    activate("win.find");
    EXPECT_TRUE(diff_->view().folds_shown());
    expect_fold_button(true, true, "Find showed every fold");
    vermilion::ui::SearchController& search = diff_->find().controller();
    search.set_text("line 1"); // lines 1 and 10 to 19 of the right side; 17 to 19 stay in view
    search.apply();
    EXPECT_EQ(find_count(*diff_), 11);
    activate("win.toggle-folds");
    expect_fold_button(true, false, "folded again");
    EXPECT_EQ(find_count(*diff_), 3);
    show_all(three_folds()); // a new comparison while Find is open
    EXPECT_TRUE(diff_->view().folds_shown());
    expect_fold_button(true, true, "a new report with Find open");
    EXPECT_EQ(find_count(*diff_), 11);
}

TEST_F(DiffWindowTest, TheFindWindowGoesWithTheDiffWindow) {
    open(parent_);
    show_all(three_folds());
    activate("win.find");
    ASSERT_NE(diff_->find().find_window(), nullptr);
    GtkWidget* find_window = GTK_WIDGET(diff_->find().find_window()->window());
    g_object_add_weak_pointer(G_OBJECT(find_window), reinterpret_cast<gpointer*>(&find_window));
    activate("win.close");
    EXPECT_TRUE(destroyed_);
    close_diff();
    EXPECT_EQ(find_window, nullptr);
}

TEST_F(DiffWindowTest, WithoutAParentOrAHostItStandsAlone) {
    DiffWindow alone(app_, nullptr, DiffWindow::Host{});
    EXPECT_EQ(gtk_window_get_transient_for(alone.window()), nullptr);
    EXPECT_FALSE(gtk_window_get_destroy_with_parent(alone.window()));
    ASSERT_TRUE(gtk_widget_activate_action(GTK_WIDGET(alone.window()), "win.refresh", nullptr));
    alone.refresh();
    gtk_window_destroy(alone.window());
}

TEST_F(DiffWindowTest, EscapeClosesTheWindowAndClosingDestroysIt) {
    open(parent_);
    EXPECT_EQ(keys_of(app_, "win.close"), std::vector<std::string>{"Escape"});
    diff_->present();
    spin(100);
    activate("win.close");
    spin(100);
    EXPECT_TRUE(destroyed_);
    EXPECT_EQ(refreshes_, 0);
    close_diff();
    // The close button of the title bar asks the same.
    open(parent_);
    diff_->present();
    spin(100);
    gtk_window_close(diff_->window());
    spin(100);
    EXPECT_TRUE(destroyed_);
    close_diff();
    open(parent_);
    diff_->close();
    spin(100);
    EXPECT_TRUE(destroyed_);
}

TEST_F(DiffWindowTest, ItIsDestroyedWithItsParent) {
    open(parent_);
    diff_->present();
    spin(100);
    gtk_window_destroy(parent_);
    parent_ = nullptr;
    spin(100);
    EXPECT_TRUE(destroyed_);
}

// `lines` lines of `columns` zeros.
std::string zeros(int lines, int columns) {
    std::string text;
    for (int line = 0; line < lines; ++line) {
        text += std::string(static_cast<std::size_t>(columns), '0') + "\n";
    }
    return text;
}

GtkAdjustment* across_of(vermilion::ui::DiffPane& pane) {
    return gtk_scrollable_get_hadjustment(GTK_SCROLLABLE(pane.view()));
}

GtkAdjustment* down_of(vermilion::ui::DiffPane& pane) {
    return gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(pane.view()));
}

int page_of(GtkAdjustment* adjustment) {
    return static_cast<int>(gtk_adjustment_get_page_size(adjustment));
}

bool scrolls(GtkAdjustment* adjustment) {
    return gtk_adjustment_get_upper(adjustment) > gtk_adjustment_get_page_size(adjustment);
}

TEST_F(DiffWindowTest, ItOpensWithTwoTextAreasOfEightyColumnsAndThirtySixLines) {
    EXPECT_EQ(kDiffOpenColumns, 80);
    EXPECT_EQ(kDiffOpenLines, 36);
    open(parent_);
    vermilion::ui::DiffView& view = diff_->view();
    const auto show = [&view](int lines, int columns) {
        const std::string text = zeros(lines, columns);
        bool done = false;
        view.show(report_of(text, text), [&done] { done = true; });
        run_until(done);
        ASSERT_TRUE(done);
    };
    show(kDiffOpenLines, kDiffOpenColumns);
    diff_->present();
    // Eighty columns beside numbers of four digits and two columns of buttons: there is room to
    // spare while there are less.
    const int wide = view.text_width(kDiffOpenColumns) + view.right().gutter().width_for(9999, 2) -
                     view.right().gutter().width_for(kDiffOpenLines, 0);
    const int high = view.text_height(kDiffOpenLines);
    vermilion::ui::DiffPane& left = view.left();
    vermilion::ui::DiffPane& right = view.right();
    EXPECT_TRUE(spin_until([&] {
        return page_of(across_of(left)) == wide && page_of(down_of(left)) == high &&
               page_of(across_of(right)) == wide && page_of(down_of(right)) == high;
    }));
    spin(200);
    // Thirty-six lines of eighty columns fit: the panes scroll neither way.
    for (vermilion::ui::DiffPane* pane : {&left, &right}) {
        EXPECT_FALSE(scrolls(across_of(*pane)));
        EXPECT_FALSE(scrolls(down_of(*pane)));
    }
    // One line more scrolls down; more columns than the room to spare scroll sideways.
    show(kDiffOpenLines + 1, kDiffOpenColumns + 40);
    EXPECT_TRUE(spin_until([&] { return scrolls(across_of(left)) && scrolls(down_of(left)); }));
    // The window can be made smaller than it opens, two text areas wide: narrower than both (the
    // four buttons of the bar may need more than one) and lower than one.
    int narrowest = 0;
    int lowest = 0;
    gtk_widget_measure(GTK_WIDGET(diff_->window()), GTK_ORIENTATION_HORIZONTAL, -1, &narrowest,
                       nullptr, nullptr, nullptr);
    gtk_widget_measure(GTK_WIDGET(diff_->window()), GTK_ORIENTATION_VERTICAL, -1, &lowest, nullptr,
                       nullptr, nullptr);
    EXPECT_LT(narrowest, 2 * wide);
    EXPECT_LT(lowest, high);
}

} // namespace
