// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the diff launcher on a real display (the tests skip without one): the one diff window
// and the comparisons shown in it, run on a worker thread.

#include "ui/diff_launcher.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/diff_job.h"
#include "core/diff_messages.h"
#include "core/editor_look.h"
#include "diff_pane_harness.h"
#include "diff_pixels.h"
#include "test_app.h"
#include "test_resource.h"
#include "ui/diff_colours.h"
#include "ui/diff_text_view.h"
#include "ui/editor_scheme.h"
#include "ui/gtkx/signal.h"

namespace {

using diff_pane_harness::buffer_of;
using diff_pane_harness::colours_of;
using diff_pane_harness::language_of;
using diff_pane_harness::text_of;
using diff_pixels::spin_until;
using vermilion::DiffReport;
using vermilion::DiffRequest;
using vermilion::EditorLook;
using vermilion::SideSource;
using vermilion::SourceKind;
using vermilion::ui::DiffLauncher;
using vermilion::ui::DiffPane;
using vermilion::ui::DiffWindow;
using vermilion::ui::kDiffComparingMessage;
using vermilion::ui::kDiffGoneMessage;

bool g_display = false;

// The test's own cache folder for the scheme files (XDG_CACHE_HOME), as in the diff view tests.
std::string& cache_root() {
    static std::string root;
    return root;
}

// A side that holds `text`, named as the file on disk (left) or the text in the editor (right).
SideSource text_side(const std::string& text, bool left) {
    SideSource source;
    source.kind = SourceKind::Text;
    source.text = text;
    source.name = std::string(left ? vermilion::kDiskName : vermilion::kEditorName);
    source.place = std::string(left ? vermilion::kDiskPlace : vermilion::kEditorPlace);
    return source;
}

DiffRequest sides_of(const std::string& left, const std::string& right) {
    DiffRequest request;
    request.left = text_side(left, true);
    request.right = text_side(right, false);
    return request;
}

// What the window should show for `request`, worked out here on the main thread.
DiffReport expected_of(const DiffRequest& request) {
    return vermilion::compare_sides(vermilion::read_sides(request, {}), {});
}

std::string pane_text(const DiffPane& pane) {
    return text_of(buffer_of(pane));
}

class DiffLauncherTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-diff-launcher-XXXXXX", nullptr);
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
        // All the tests of the process share one application (test_app.h).
        static GtkApplication* const app =
            test_app::registered("io.github.adamjeremy_sk.VermilionDiffLauncherTest");
        app_ = app;
        ASSERT_NE(app_, nullptr);
        parent_ = GTK_WINDOW(gtk_window_new()); // destroyed in TearDown unless a test did
        launcher_ = std::make_unique<DiffLauncher>(app_, [this] {
            ++ticks_;
            return "10:00:0" + std::to_string(ticks_);
        });
    }

    void TearDown() override {
        launcher_.reset();
        if (parent_ != nullptr) {
            gtk_window_destroy(parent_);
        }
        std::error_code error;
        if (!folder_.empty()) {
            std::filesystem::remove_all(folder_, error);
        }
    }

    // A request over parent_ whose take() counts in takes_ and gives `left` against `right`.
    DiffLauncher::Request text_request(const std::string& left, const std::string& right) {
        DiffLauncher::Request request;
        request.parent = parent_;
        request.left_label = "On disk: a.txt";
        request.right_label = "In the editor: a.txt";
        request.take = [this, left, right]() -> std::optional<DiffRequest> {
            ++takes_;
            return sides_of(left, right);
        };
        return request;
    }

    // A new file `name` holding `text` in the test's folder; its path.
    std::string write_file(const char* name, const std::string& text) {
        if (folder_.empty()) {
            gchar* made = g_dir_make_tmp("vermilion-diff-files-XXXXXX", nullptr);
            std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
            folder_ = folder ? folder.get() : "";
        }
        const std::string path = folder_ + "/" + name;
        EXPECT_TRUE(g_file_set_contents(path.c_str(), text.c_str(), -1, nullptr));
        return path;
    }

    // Runs the main loop until the comparison is in both panes.
    bool settle() {
        return spin_until([this] { return !launcher_->busy(); });
    }

    // Runs the main loop until nothing waits in it.
    static void drain() {
        spin_until([] { return g_main_context_pending(nullptr) == FALSE; });
    }

    void activate(const char* action) {
        ASSERT_TRUE(
            gtk_widget_activate_action(GTK_WIDGET(launcher_->window()->window()), action, nullptr));
    }

    std::string message() { return launcher_->window()->view().message(); }

    GtkApplication* app_ = nullptr; // the shared application, borrowed
    GtkWindow* parent_ = nullptr;
    std::unique_ptr<DiffLauncher> launcher_;
    std::string folder_;
    int ticks_ = 0; // the clock's answers so far
    int takes_ = 0; // the calls of text_request()'s take()
};

TEST(DiffTitle, TheTimeFollowsTheLabelInBrackets) {
    EXPECT_EQ(vermilion::ui::diff_title("On disk: main.cpp", "12:04:31"),
              "On disk: main.cpp (12:04:31)");
    EXPECT_EQ(vermilion::ui::diff_title("", "09:00:00"), " (09:00:00)");
}

TEST(DiffTitle, TheTimeOfDayHasTwentyFourHoursAndTwoDigitsEach) {
    g_autoptr(GDateTime) evening = g_date_time_new_utc(2026, 11, 29, 21, 5, 9.0);
    g_autoptr(GDateTime) morning = g_date_time_new_utc(2026, 1, 2, 9, 4, 3.0);
    g_autoptr(GDateTime) midnight = g_date_time_new_utc(2026, 1, 2, 0, 0, 0.0);
    EXPECT_EQ(vermilion::ui::time_of_day(evening), "21:05:09");
    EXPECT_EQ(vermilion::ui::time_of_day(morning), "09:04:03");
    EXPECT_EQ(vermilion::ui::time_of_day(midnight), "00:00:00");
}

void count_criticals(const gchar*, GLogLevelFlags, const gchar*, gpointer data) {
    ++*static_cast<int*>(data);
}

TEST(DiffTitle, NoTimeGivesAnEmptyTextWithoutACritical) {
    int criticals = 0;
    const guint handler =
        g_log_set_handler("GLib", G_LOG_LEVEL_CRITICAL, count_criticals, &criticals);
    const std::string text = vermilion::ui::time_of_day(nullptr);
    g_log_remove_handler("GLib", handler);
    EXPECT_EQ(text, "");
    EXPECT_EQ(criticals, 0);
}

TEST_F(DiffLauncherTest, ARequestOpensTheWindowOverItsParentAndShowsTheComparison) {
    EXPECT_EQ(launcher_->window(), nullptr);
    EXPECT_FALSE(launcher_->busy());
    launcher_->compare(text_request("a\nb\n", "a\nc\n"));
    DiffWindow* diff = launcher_->window();
    ASSERT_NE(diff, nullptr);
    EXPECT_TRUE(gtk_widget_get_visible(GTK_WIDGET(diff->window())));
    EXPECT_EQ(gtk_window_get_transient_for(diff->window()), parent_);
    EXPECT_EQ(diff->view().left_title(), "On disk: a.txt (10:00:01)");
    EXPECT_EQ(diff->view().right_title(), "In the editor: a.txt (10:00:01)");
    EXPECT_EQ(message(), kDiffComparingMessage);
    EXPECT_FALSE(diff->view().formats_shown());
    EXPECT_TRUE(launcher_->busy());
    EXPECT_EQ(takes_, 1);
    ASSERT_TRUE(settle());
    const DiffReport expected = expected_of(sides_of("a\nb\n", "a\nc\n"));
    EXPECT_EQ(message(), expected.message);
    EXPECT_EQ(diff->view().formats(), expected.formats);
    EXPECT_EQ(pane_text(diff->view().left()), expected.left_text);
    EXPECT_EQ(pane_text(diff->view().right()), expected.right_text);
    EXPECT_EQ(takes_, 1);
    EXPECT_EQ(ticks_, 1);
}

TEST_F(DiffLauncherTest, AnEmptyClockGivesTheLocalTime) {
    launcher_ = std::make_unique<DiffLauncher>(app_);
    launcher_->compare(text_request("a\n", "a\n"));
    const std::string title = launcher_->window()->view().left_title();
    EXPECT_TRUE(g_regex_match_simple("^On disk: a\\.txt \\([0-9]{2}:[0-9]{2}:[0-9]{2}\\)$",
                                     title.c_str(), G_REGEX_DEFAULT, G_REGEX_MATCH_DEFAULT))
        << title;
    ASSERT_TRUE(settle());
}

TEST_F(DiffLauncherTest, TheReadComesOnceAfterBothFilesAreReadAndRefreshReadsThemAgain) {
    DiffLauncher::Request request;
    request.parent = parent_;
    request.left_label = "first.txt";
    request.right_label = "second.txt";
    const std::string first = write_file("first.txt", "one\ntwo\n");
    const std::string second = write_file("second.txt", "one\nthree\n");
    request.take = [first, second]() -> std::optional<DiffRequest> {
        DiffRequest sides;
        sides.left.kind = SourceKind::File;
        sides.left.path = first;
        sides.left.name = "\"first.txt\"";
        sides.left.place = "in first.txt";
        sides.right.kind = SourceKind::File;
        sides.right.path = second;
        sides.right.name = "\"second.txt\"";
        sides.right.place = "in second.txt";
        return sides;
    };
    int reads = 0;
    request.read = [&reads, first, second] {
        ++reads;
        // The snapshot is taken: the files may go, as the temporary files of git difftool do.
        std::error_code error;
        std::filesystem::remove(first, error);
        std::filesystem::remove(second, error);
    };
    launcher_->compare(std::move(request));
    EXPECT_EQ(reads, 0);
    ASSERT_TRUE(settle());
    EXPECT_EQ(reads, 1);
    EXPECT_EQ(pane_text(launcher_->window()->view().left()), "one\ntwo");
    EXPECT_EQ(pane_text(launcher_->window()->view().right()), "one\nthree");
    EXPECT_EQ(message(), "Change 1 of 1: line 2 in first.txt, line 2 in second.txt");
    activate("win.refresh");
    ASSERT_TRUE(settle());
    EXPECT_EQ(reads, 1);
    EXPECT_EQ(message(), vermilion::missing_message("\"first.txt\""));
    EXPECT_EQ(pane_text(launcher_->window()->view().left()), "");
    EXPECT_EQ(launcher_->window()->view().left_title(), "first.txt (10:00:02)");
}

TEST_F(DiffLauncherTest, RefreshTakesTheSidesAgainWithANewTime) {
    DiffLauncher::Request request = text_request("", "");
    request.take = [this]() -> std::optional<DiffRequest> {
        ++takes_;
        return takes_ == 1 ? sides_of("a\n", "b\n") : sides_of("x\n", "x\n");
    };
    launcher_->compare(std::move(request));
    ASSERT_TRUE(settle());
    EXPECT_EQ(pane_text(launcher_->window()->view().left()), "a");
    activate("win.refresh");
    EXPECT_EQ(takes_, 2);
    EXPECT_EQ(launcher_->window()->view().left_title(), "On disk: a.txt (10:00:02)");
    EXPECT_EQ(launcher_->window()->view().right_title(), "In the editor: a.txt (10:00:02)");
    EXPECT_EQ(message(), kDiffComparingMessage);
    EXPECT_EQ(pane_text(launcher_->window()->view().left()), "");
    EXPECT_TRUE(launcher_->busy());
    ASSERT_TRUE(settle());
    EXPECT_EQ(message(), vermilion::identical_message());
    EXPECT_EQ(pane_text(launcher_->window()->view().left()), "x");
    EXPECT_EQ(pane_text(launcher_->window()->view().right()), "x");
}

TEST_F(DiffLauncherTest, WhenASideIsGoneRefreshSaysSoAndKeepsTheTitles) {
    DiffLauncher::Request request = text_request("", "");
    request.take = [this]() -> std::optional<DiffRequest> {
        ++takes_;
        if (takes_ == 1) {
            return sides_of("a\n", "b\n");
        }
        return std::nullopt;
    };
    launcher_->compare(std::move(request));
    EXPECT_TRUE(launcher_->busy());
    activate("win.refresh"); // while the first comparison runs
    EXPECT_EQ(takes_, 2);
    EXPECT_FALSE(launcher_->busy());
    EXPECT_EQ(message(), kDiffGoneMessage);
    EXPECT_FALSE(launcher_->window()->view().formats_shown());
    EXPECT_EQ(pane_text(launcher_->window()->view().left()), "");
    EXPECT_EQ(pane_text(launcher_->window()->view().right()), "");
    EXPECT_EQ(launcher_->window()->view().left_title(), "On disk: a.txt (10:00:01)");
    EXPECT_EQ(ticks_, 1);
    drain();
    EXPECT_EQ(message(), kDiffGoneMessage);
}

// A side that has to be asked for (the clipboard): take() waits until it is there.
TEST_F(DiffLauncherTest, APreparedRequestTakesItsSidesOnceItIsReady) {
    std::vector<std::function<void()>> ready;
    DiffLauncher::Request request = text_request("a\n", "b\n");
    request.prepare = [&ready](std::function<void()> call) { ready.push_back(std::move(call)); };
    launcher_->compare(std::move(request));
    ASSERT_EQ(ready.size(), std::size_t{1});
    EXPECT_EQ(takes_, 0);
    EXPECT_TRUE(launcher_->busy());
    EXPECT_EQ(message(), kDiffComparingMessage);
    ready[0]();
    EXPECT_EQ(takes_, 1);
    ready[0](); // a second call does nothing
    EXPECT_EQ(takes_, 1);
    ASSERT_TRUE(settle());
    EXPECT_EQ(pane_text(launcher_->window()->view().left()), "a");
    activate("win.refresh"); // and every Refresh asks again
    ASSERT_EQ(ready.size(), std::size_t{2});
    ready[0](); // the answer to the first one is too late
    EXPECT_EQ(takes_, 1);
    ready[1]();
    EXPECT_EQ(takes_, 2);
    ASSERT_TRUE(settle());
}

TEST_F(DiffLauncherTest, AnAnswerAfterTheWindowOrTheLauncherIsGoneDoesNothing) {
    std::vector<std::function<void()>> ready;
    for (int round = 0; round < 2; ++round) {
        DiffLauncher::Request request = text_request("a\n", "b\n");
        request.take = [this]() -> std::optional<DiffRequest> {
            ++takes_;
            return std::nullopt;
        };
        request.prepare = [&ready](std::function<void()> call) {
            ready.push_back(std::move(call));
        };
        launcher_->compare(std::move(request));
        if (round == 0) {
            activate("win.close");
            ready[0]();
        }
    }
    launcher_.reset();
    ready[1]();
    EXPECT_EQ(takes_, 0);
}

TEST_F(DiffLauncherTest, ARequestCanSayWhyThereIsNothingToCompare) {
    DiffLauncher::Request request = text_request("", "");
    request.take = []() -> std::optional<DiffRequest> { return std::nullopt; };
    request.gone = [] { return std::string("Nothing there."); };
    launcher_->compare(std::move(request));
    EXPECT_EQ(message(), "Nothing there.");
    EXPECT_FALSE(launcher_->busy());
}

TEST_F(DiffLauncherTest, AFirstTakeThatGivesNothingShowsTheMessageAndCallsTheReadAndTheReturn) {
    DiffLauncher::Request request; // no take
    request.parent = parent_;
    int reads = 0;
    int returns = 0;
    request.read = [&reads] { ++reads; };
    request.closed = [&returns] { ++returns; };
    launcher_->compare(std::move(request));
    EXPECT_EQ(reads, 1);
    ASSERT_NE(launcher_->window(), nullptr);
    EXPECT_FALSE(launcher_->busy());
    EXPECT_EQ(message(), kDiffGoneMessage);
    EXPECT_EQ(launcher_->window()->view().left_title(), "");
    EXPECT_EQ(ticks_, 0);
    EXPECT_EQ(returns, 0);
    activate("win.close"); // the return comes whatever the window shows
    EXPECT_EQ(returns, 1);
    EXPECT_EQ(reads, 1);
}

TEST_F(DiffLauncherTest, ANewRequestReusesTheWindowAndCancelsTheComparisonInProgress) {
    DiffLauncher::Request first = text_request("a\n", "b\n");
    int first_reads = 0;
    first.read = [&first_reads] { ++first_reads; };
    launcher_->compare(std::move(first));
    GtkWindow* window = launcher_->window()->window();
    bool destroyed = false;
    vermilion::gtkx::SignalConnection watch_window = vermilion::gtkx::connect<void(GtkWidget*)>(
        GTK_WIDGET(window), "destroy", [&destroyed](GtkWidget*) { destroyed = true; });
    DiffLauncher::Request second = text_request("same\n", "same\n");
    int second_reads = 0;
    second.read = [&second_reads] { ++second_reads; };
    launcher_->compare(std::move(second));
    EXPECT_EQ(first_reads, 1); // its snapshot will never be taken
    EXPECT_EQ(second_reads, 0);
    EXPECT_FALSE(destroyed);
    EXPECT_EQ(launcher_->window()->window(), window);
    // Every message the status line shows from here on, in order.
    std::vector<std::string> seen;
    const auto watch = [this, &seen] {
        const std::string now = message();
        if (seen.empty() || seen.back() != now) {
            seen.push_back(now);
        }
        return !launcher_->busy();
    };
    ASSERT_TRUE(spin_until(watch));
    spin_until([&watch] {
        watch();
        return g_main_context_pending(nullptr) == FALSE;
    });
    EXPECT_EQ(seen, (std::vector<std::string>{std::string(kDiffComparingMessage),
                                              vermilion::identical_message()}));
    EXPECT_EQ(pane_text(launcher_->window()->view().left()), "same");
    EXPECT_EQ(first_reads, 1);
    EXPECT_EQ(second_reads, 1);
    activate("win.refresh");
    EXPECT_EQ(takes_, 3); // the second request's take, again
    ASSERT_TRUE(settle());
}

TEST_F(DiffLauncherTest, ClosingTheWindowCallsThePendingReadAndDropsTheComparison) {
    DiffLauncher::Request request = text_request("a\n", "b\n");
    int reads = 0;
    request.read = [&reads] { ++reads; };
    launcher_->compare(std::move(request));
    EXPECT_TRUE(launcher_->busy());
    activate("win.close");
    EXPECT_EQ(reads, 1);
    EXPECT_EQ(launcher_->window(), nullptr);
    EXPECT_FALSE(launcher_->busy());
    drain();
    EXPECT_EQ(launcher_->window(), nullptr);
    EXPECT_EQ(reads, 1);
    // The next request opens a new window.
    launcher_->compare(text_request("b\n", "b\n"));
    ASSERT_NE(launcher_->window(), nullptr);
    ASSERT_TRUE(settle());
    EXPECT_EQ(message(), vermilion::identical_message());
}

TEST_F(DiffLauncherTest, DestroyingTheParentClosesTheWindowAndCallsTheReadButNoReturn) {
    int returns = 0;
    int reads = 0;
    DiffLauncher::Request request = text_request("a\n", "b\n");
    request.closed = [&returns] { ++returns; };
    request.read = [&reads] { ++reads; };
    launcher_->compare(std::move(request));
    gtk_window_destroy(parent_); // Quit
    parent_ = nullptr;
    EXPECT_EQ(launcher_->window(), nullptr);
    EXPECT_FALSE(launcher_->busy());
    EXPECT_EQ(reads, 1);
    EXPECT_EQ(returns, 0);
    drain();
    EXPECT_EQ(launcher_->window(), nullptr);
    EXPECT_EQ(returns, 0);
}

TEST_F(DiffLauncherTest, DestroyingTheLauncherClosesTheWindowAndCallsNothing) {
    int returns = 0;
    int reads = 0;
    DiffLauncher::Request request = text_request("a\n", "b\n");
    request.closed = [&returns] { ++returns; };
    request.read = [&reads] { ++reads; };
    launcher_->compare(std::move(request));
    bool destroyed = false;
    vermilion::gtkx::SignalConnection watch = vermilion::gtkx::connect<void(GtkWidget*)>(
        GTK_WIDGET(launcher_->window()->window()), "destroy",
        [&destroyed](GtkWidget*) { destroyed = true; });
    launcher_.reset();
    EXPECT_TRUE(destroyed);
    EXPECT_EQ(reads, 0);
    EXPECT_EQ(returns, 0);
    drain();
    EXPECT_EQ(reads, 0);
}

TEST_F(DiffLauncherTest, ClosingTheWindowCallsTheReturnsOnceInTheOrderTheRequestsCame) {
    std::vector<std::string> calls;
    DiffLauncher::Request a = text_request("a\n", "a\n");
    a.closed = [&calls] { calls.push_back("a"); };
    launcher_->compare(std::move(a));
    launcher_->compare(text_request("b\n", "b\n")); // no return
    DiffLauncher::Request c = text_request("c\n", "c\n");
    c.closed = [&calls] { calls.push_back("c"); };
    launcher_->compare(std::move(c));
    ASSERT_TRUE(settle());
    EXPECT_TRUE(calls.empty());
    activate("win.close");
    EXPECT_EQ(launcher_->window(), nullptr);
    EXPECT_FALSE(launcher_->busy());
    EXPECT_EQ(calls, (std::vector<std::string>{"a", "c"}));
    drain();
    EXPECT_EQ(calls.size(), 2u);
}

TEST_F(DiffLauncherTest, AReturnMayAskForANewComparison) {
    int returns = 0;
    DiffLauncher::Request a = text_request("a\n", "b\n");
    a.closed = [this, &returns] {
        DiffLauncher::Request again = text_request("n\n", "n\n");
        again.closed = [&returns] { ++returns; };
        launcher_->compare(std::move(again));
    };
    launcher_->compare(std::move(a));
    ASSERT_TRUE(settle());
    activate("win.close");
    ASSERT_NE(launcher_->window(), nullptr);
    EXPECT_TRUE(gtk_widget_get_visible(GTK_WIDGET(launcher_->window()->window())));
    ASSERT_TRUE(settle());
    EXPECT_EQ(message(), vermilion::identical_message());
    // The close button of the title bar ends it the same way.
    gtk_window_close(launcher_->window()->window());
    EXPECT_EQ(launcher_->window(), nullptr);
    EXPECT_EQ(returns, 1);
}

TEST_F(DiffLauncherTest, ALaterRequestWithAParentMakesTheWindowTransientForIt) {
    int returns = 0;
    DiffLauncher::Request alone = text_request("a\n", "a\n");
    alone.parent = nullptr; // vermilion --diff
    launcher_->compare(std::move(alone));
    GtkWindow* window = launcher_->window()->window();
    EXPECT_EQ(gtk_window_get_transient_for(window), nullptr);
    launcher_->compare(text_request("b\n", "b\n"));
    EXPECT_EQ(launcher_->window()->window(), window);
    EXPECT_EQ(gtk_window_get_transient_for(window), parent_);
    EXPECT_TRUE(gtk_window_get_destroy_with_parent(window));
    DiffLauncher::Request again = text_request("c\n", "c\n");
    again.parent = nullptr;
    again.closed = [&returns] { ++returns; };
    launcher_->compare(std::move(again));
    EXPECT_EQ(gtk_window_get_transient_for(window), parent_);
    ASSERT_TRUE(settle());
    gtk_window_destroy(parent_);
    parent_ = nullptr;
    EXPECT_EQ(launcher_->window(), nullptr);
    EXPECT_EQ(returns, 0);
}

TEST_F(DiffLauncherTest, TheLookReachesBothPanesBeforeAndAfterTheWindowOpens) {
    EditorLook dark;
    dark.dark = true;
    dark.tab_width = 8;
    launcher_->apply_look(dark);
    launcher_->compare(text_request("a\n", "b\n"));
    const std::string dark_colours =
        colours_of(vermilion::ui::diff_shade_colours(vermilion::ui::editor_scheme(true), true));
    for (DiffPane* pane :
         {&launcher_->window()->view().left(), &launcher_->window()->view().right()}) {
        EXPECT_EQ(gtk_source_view_get_tab_width(GTK_SOURCE_VIEW(pane->view())), 8u);
        EXPECT_EQ(colours_of(vermilion::ui::diff_text_view_paint(pane->view())->colours),
                  dark_colours);
    }
    EditorLook light;
    light.tab_width = 4;
    launcher_->apply_look(light);
    const std::string light_colours =
        colours_of(vermilion::ui::diff_shade_colours(vermilion::ui::editor_scheme(false), false));
    for (DiffPane* pane :
         {&launcher_->window()->view().left(), &launcher_->window()->view().right()}) {
        EXPECT_EQ(gtk_source_view_get_tab_width(GTK_SOURCE_VIEW(pane->view())), 4u);
        EXPECT_EQ(colours_of(vermilion::ui::diff_text_view_paint(pane->view())->colours),
                  light_colours);
    }
    ASSERT_TRUE(settle());
}

TEST_F(DiffLauncherTest, EachPaneTakesTheLanguageOfItsSide) {
    DiffLauncher::Request request = text_request("int a;\n", "int b;\n");
    request.take = []() -> std::optional<DiffRequest> {
        DiffRequest sides = sides_of("int a;\n", "int b;\n");
        sides.left.syntax_file = "/somewhere/main.cpp";
        sides.right.syntax_file = "CMakeLists.txt";
        return sides;
    };
    launcher_->compare(std::move(request));
    ASSERT_TRUE(settle());
    EXPECT_EQ(language_of(launcher_->window()->view().left()), "cpp");
    EXPECT_EQ(language_of(launcher_->window()->view().right()), "cmake");
    launcher_->compare(text_request("a\n", "b\n"));
    ASSERT_TRUE(settle());
    EXPECT_EQ(language_of(launcher_->window()->view().left()), "");
    EXPECT_EQ(language_of(launcher_->window()->view().right()), "");
}

} // namespace
