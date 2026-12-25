// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for a search that gives up on a costly pattern: session, status line, Replace All.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtksourceview/gtksource.h>

#include <functional>
#include <memory>
#include <string>
#include <utility>

#include "core/search_messages.h"
#include "core/search_options.h"
#include "ui/debounce_timer.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/replace_controller.h"
#include "ui/search_controller.h"
#include "ui/search_session.h"

namespace {

using vermilion::search_gave_up_message;
using vermilion::SearchOptions;
using vermilion::gtkx::ObjectPtr;
using vermilion::ui::DebounceTimer;
using vermilion::ui::FindResult;
using vermilion::ui::ReplaceAllResult;
using vermilion::ui::ReplaceController;
using vermilion::ui::ReplaceScope;
using vermilion::ui::ReplaceStart;
using vermilion::ui::SearchController;
using vermilion::ui::SearchSession;

// Nested repetition: on a run of 30 letters a that ends in "!", PCRE2 passes its match limit
// (about 10 million steps) and the library gives up the search.
const char* const kCostly = "^(a+)+$";

// A line on which kCostly gives up, after a first line it does not match.
std::string costly_text() {
    return "x\n" + std::string(30, 'a') + "!\n";
}

// `lines` lines of "aa", which kCostly matches cheaply, then the line on which it gives up.
std::string cheap_lines_then_costly(int lines) {
    std::string text;
    for (int i = 0; i < lines; ++i) {
        text += "aa\n";
    }
    return text + std::string(30, 'a') + "!\n";
}

// The library searches a stretch of text ahead at once (about a hundred short lines in
// GtkSourceView 5.12) and gives up for all of it, so the cheap matches that a run replaces
// before the stop lie further than that from the costly line.
const int kCheapLines = 200;

// What cheap_lines_then_costly(kCheapLines) becomes when Replace All puts "b" for each "aa".
std::string replaced_then_costly() {
    std::string text;
    for (int i = 0; i < kCheapLines; ++i) {
        text += "b\n";
    }
    return text + std::string(30, 'a') + "!\n";
}

SearchOptions regex_of(const std::string& text) {
    SearchOptions options;
    options.text = text;
    options.regex = true;
    return options;
}

SearchOptions plain(const std::string& text) {
    SearchOptions options;
    options.text = text;
    return options;
}

// Runs the main loop until `done` returns true, for at most five seconds.
void wait_until(const std::function<bool()>& done) {
    const gint64 deadline = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

// A timer that never fires on its own: the tests apply the typed text themselves.
class StillTimer : public DebounceTimer {
public:
    void start(unsigned, std::function<void()> fire) override { fire_ = std::move(fire); }
    void stop() override { fire_ = nullptr; }

private:
    std::function<void()> fire_;
};

// The scheduler of a Replace All job: fire_now() runs the next slice.
class StepTimer : public DebounceTimer {
public:
    void start(unsigned, std::function<void()> fire) override { fire_ = std::move(fire); }
    void stop() override { fire_ = nullptr; }
    bool fire_now() {
        std::function<void()> fire = std::move(fire_);
        fire_ = nullptr;
        if (!fire) {
            return false;
        }
        fire();
        return true;
    }

private:
    std::function<void()> fire_;
};

class SearchGaveUpTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { gtk_source_init(); }

    void SetUp() override {
        buffer_ = ObjectPtr<GtkSourceBuffer>::adopt(gtk_source_buffer_new(nullptr));
    }

    GtkTextBuffer* text_buffer() const { return GTK_TEXT_BUFFER(buffer_.get()); }

    // Puts `text` into buffer_ with the cursor at the start.
    void put(const std::string& text) {
        gtk_text_buffer_begin_irreversible_action(text_buffer());
        gtk_text_buffer_set_text(text_buffer(), text.c_str(), -1);
        gtk_text_buffer_end_irreversible_action(text_buffer());
        GtkTextIter start;
        gtk_text_buffer_get_start_iter(text_buffer(), &start);
        gtk_text_buffer_place_cursor(text_buffer(), &start);
    }

    // Selects the whole text.
    void select_all() {
        GtkTextIter start;
        GtkTextIter end;
        gtk_text_buffer_get_bounds(text_buffer(), &start, &end);
        gtk_text_buffer_select_range(text_buffer(), &end, &start);
    }

    std::string text() const {
        GtkTextIter start;
        GtkTextIter end;
        gtk_text_buffer_get_bounds(text_buffer(), &start, &end);
        gchar* raw = gtk_text_buffer_get_text(text_buffer(), &start, &end, TRUE);
        std::string result = raw;
        g_free(raw);
        return result;
    }

    ObjectPtr<GtkSourceBuffer> buffer_;
};

TEST_F(SearchGaveUpTest, ACostlyPatternGivesUpAndFindsNothing) {
    put(costly_text());
    SearchSession session(buffer_.get());
    session.set_options(regex_of(kCostly));
    wait_until([&] { return !session.searching(); });
    EXPECT_TRUE(session.gave_up());
    EXPECT_EQ(session.count(), 0);
    const FindResult next = session.find_next();
    EXPECT_FALSE(next.found);
    EXPECT_FALSE(session.find_previous().found);
    EXPECT_TRUE(session.gave_up());
}

TEST_F(SearchGaveUpTest, ACheapPatternOnTheSameTextDoesNotGiveUp) {
    put(costly_text());
    SearchSession session(buffer_.get());
    session.set_options(regex_of("^a+!$"));
    wait_until([&] { return !session.searching(); });
    EXPECT_EQ(session.count(), 1);
    EXPECT_FALSE(session.gave_up());
    EXPECT_TRUE(session.find_next().found);
}

TEST_F(SearchGaveUpTest, ANewPatternEndsTheStop) {
    put(costly_text());
    SearchSession session(buffer_.get());
    session.set_options(regex_of(kCostly));
    wait_until([&] { return session.gave_up(); });
    ASSERT_TRUE(session.gave_up());
    session.set_options(regex_of("a+"));
    wait_until([&] { return !session.searching(); });
    EXPECT_EQ(session.count(), 1);
    EXPECT_FALSE(session.gave_up());
}

TEST_F(SearchGaveUpTest, APlainSearchForTheSameTextNeverGivesUp) {
    put(costly_text() + "^(a+)+$\n");
    SearchSession session(buffer_.get());
    session.set_options(plain(kCostly));
    wait_until([&] { return !session.searching(); });
    EXPECT_EQ(session.count(), 1);
    EXPECT_FALSE(session.gave_up());
}

TEST_F(SearchGaveUpTest, ASearchThatIsNotActiveNeverGivesUp) {
    put(costly_text());
    SearchSession session(buffer_.get());
    EXPECT_FALSE(session.gave_up());
    session.set_options(regex_of(kCostly));
    wait_until([&] { return session.gave_up(); });
    ASSERT_TRUE(session.gave_up());
    session.set_options(regex_of(""));
    EXPECT_FALSE(session.gave_up());
    session.set_options(regex_of("(a+"));
    EXPECT_FALSE(session.gave_up());
}

TEST_F(SearchGaveUpTest, FindNextMeetsTheLimitAtOnceAndSaysSo) {
    put(costly_text());
    SearchSession session(buffer_.get());
    int calls = 0;
    session.set_on_count_changed([&] { ++calls; });
    session.set_options(regex_of(kCostly));
    calls = 0;
    EXPECT_FALSE(session.find_next().found);
    EXPECT_TRUE(session.gave_up());
    EXPECT_GE(calls, 1);
}

TEST_F(SearchGaveUpTest, AReplaceAllRunSaysItGaveUpAfterWhatItReplaced) {
    put(cheap_lines_then_costly(kCheapLines));
    SearchSession session(buffer_.get());
    session.set_options(regex_of(kCostly));
    ASSERT_TRUE(session.begin_replace_run("b", 0, gtk_text_buffer_get_char_count(text_buffer())));
    EXPECT_TRUE(session.replace_run_slice(0, 0).finished);
    const ReplaceAllResult result = session.end_replace_run();
    EXPECT_EQ(result.count, 200u);
    EXPECT_TRUE(result.gave_up);
    EXPECT_EQ(text(), replaced_then_costly());
}

TEST_F(SearchGaveUpTest, AnOrdinaryReplaceAllRunDoesNotSayItGaveUp) {
    put("aa\naa\n");
    SearchSession session(buffer_.get());
    session.set_options(regex_of(kCostly));
    ASSERT_TRUE(session.begin_replace_run("b", 0, gtk_text_buffer_get_char_count(text_buffer())));
    EXPECT_TRUE(session.replace_run_slice(0, 0).finished);
    const ReplaceAllResult result = session.end_replace_run();
    EXPECT_EQ(result.count, 2u);
    EXPECT_FALSE(result.gave_up);
}

TEST_F(SearchGaveUpTest, TheStatusLineSaysTheSearchStopped) {
    put(costly_text());
    SearchController controller(std::make_unique<StillTimer>());
    controller.set_buffer(buffer_.get());
    controller.set_regex(true);
    controller.set_text(kCostly);
    controller.apply();
    wait_until([&] { return controller.status() == search_gave_up_message(); });
    EXPECT_EQ(controller.status(), search_gave_up_message());
    EXPECT_TRUE(controller.status_is_problem());
    controller.set_text("a+");
    controller.apply();
    wait_until([&] { return controller.status() == "1 match"; });
    EXPECT_EQ(controller.status(), "1 match");
    EXPECT_FALSE(controller.status_is_problem());
}

TEST_F(SearchGaveUpTest, FindNextShowsTheStopAtOnce) {
    put(costly_text());
    SearchController controller(std::make_unique<StillTimer>());
    controller.set_buffer(buffer_.get());
    controller.set_regex(true);
    controller.set_text(kCostly);
    EXPECT_FALSE(controller.find_next().found);
    EXPECT_EQ(controller.status(), search_gave_up_message());
    EXPECT_TRUE(controller.status_is_problem());
}

TEST_F(SearchGaveUpTest, ReplaceAllSaysHowFarItGotBeforeTheStop) {
    put(cheap_lines_then_costly(kCheapLines));
    SearchController search(std::make_unique<StillTimer>());
    std::unique_ptr<StepTimer> owned = std::make_unique<StepTimer>();
    StepTimer* timer = owned.get();
    ReplaceController replace(search, std::move(owned));
    search.set_buffer(buffer_.get());
    search.set_regex(true);
    search.set_text(kCostly);
    replace.set_replacement("b");
    ASSERT_EQ(replace.start_replace_all(), ReplaceStart::Started);
    for (int fired = 0; fired < 100 && timer->fire_now(); ++fired) {
    }
    EXPECT_FALSE(replace.job_active());
    EXPECT_EQ(search.status(),
              "Stopped after replacing 200 matches: the pattern is too costly here");
    EXPECT_EQ(text(), replaced_then_costly());
}

TEST_F(SearchGaveUpTest, ReplaceAllInASelectionSaysSoBeforeTheStop) {
    put(cheap_lines_then_costly(kCheapLines));
    SearchController search(std::make_unique<StillTimer>());
    std::unique_ptr<StepTimer> owned = std::make_unique<StepTimer>();
    StepTimer* timer = owned.get();
    ReplaceController replace(search, std::move(owned));
    search.set_buffer(buffer_.get());
    select_all();
    replace.capture_selection();
    ASSERT_TRUE(replace.choose_scope(ReplaceScope::SelectionOnly));
    search.set_regex(true);
    search.set_text(kCostly);
    replace.set_replacement("b");
    ASSERT_EQ(replace.start_replace_all(), ReplaceStart::Started);
    for (int fired = 0; fired < 100 && timer->fire_now(); ++fired) {
    }
    EXPECT_FALSE(replace.job_active());
    EXPECT_EQ(search.status(), "Stopped after replacing 200 matches in the selection: the pattern "
                               "is too costly here");
    EXPECT_EQ(text(), replaced_then_costly());
}

TEST_F(SearchGaveUpTest, ReplaceAllOnAStoppedSearchReplacesNothingAndSaysWhy) {
    put(costly_text());
    SearchController search(std::make_unique<StillTimer>());
    std::unique_ptr<StepTimer> owned = std::make_unique<StepTimer>();
    StepTimer* timer = owned.get();
    ReplaceController replace(search, std::move(owned));
    search.set_buffer(buffer_.get());
    search.set_regex(true);
    search.set_text(kCostly);
    search.apply();
    wait_until([&] { return search.status() == search_gave_up_message(); });
    replace.set_replacement("b");
    ASSERT_EQ(replace.start_replace_all(), ReplaceStart::Started);
    for (int fired = 0; fired < 100 && timer->fire_now(); ++fired) {
    }
    EXPECT_FALSE(replace.job_active());
    EXPECT_EQ(search.status(), "Stopped, nothing was replaced: the pattern is too costly here");
    EXPECT_EQ(text(), costly_text());
}

} // namespace
