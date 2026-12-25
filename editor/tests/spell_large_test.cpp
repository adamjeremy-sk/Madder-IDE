// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of spell checking a 20 MB document on a real display (they skip without one): the part in
// view is marked at once, and no step of the adapter stalls the main loop.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>

#include "diff_pixels.h"
#include "spell_test_util.h"

namespace {

using spell_test::SpellDisplayTest;

constexpr std::size_t kSize = 20u * 1024 * 1024;

// The most processor time one step of the adapter may take on the main thread. The steps measure 5
// to 30 ms; the bound leaves room for a slower machine.
constexpr std::int64_t kLongestStepUs = 150 * 1000;

// How long the main loop's longest stall is while it runs for `ms` milliseconds: the largest gap
// between two calls of a timeout of high priority that asks to run every millisecond.
std::int64_t longest_stall(int ms) {
    struct Watch {
        std::int64_t last = 0;
        std::int64_t longest = 0;
    } watch;
    watch.last = g_get_monotonic_time();
    const guint source = g_timeout_add_full(
        G_PRIORITY_HIGH, 1,
        [](gpointer data) -> gboolean {
            auto* seen = static_cast<Watch*>(data);
            const std::int64_t now = g_get_monotonic_time();
            seen->longest = std::max(seen->longest, now - seen->last);
            seen->last = now;
            return G_SOURCE_CONTINUE;
        },
        &watch, nullptr);
    diff_pixels::spin(ms);
    g_source_remove(source);
    return watch.longest;
}

std::string repeated(const std::string& lines) {
    std::string text;
    text.reserve(kSize + lines.size());
    while (text.size() < kSize) {
        text += lines;
    }
    return text;
}

const std::string kCode = "/* A comment with some wrods in it, and more text here. */\n"
                          "static int function_name(int argument) { return printf(\"Hello wrold "
                          "%d\\n\", argument); }\n";
const std::string kProse = "The quick brown fox jumps over the lazy dog, then wrold turns. "
                           "Plain prose with erors in it, line after line of it.\n";

class SpellLargeTest : public SpellDisplayTest {
protected:
    // Shows `text` in `language`, measures the stalls without spell checking and with it, and
    // checks that the first line in view is marked and that no step took too long.
    void measure(const std::string& text, const char* language, const char* name) {
        show(text, language, 800, 600, false);
        const std::int64_t without = longest_stall(3000);
        adapter_ = std::make_unique<vermilion::ui::SpellAdapter>(buffer_, view_, *checker_,
                                                                 [this] { return busy_; });
        const std::int64_t marked_by = g_get_monotonic_time();
        ASSERT_TRUE(diff_pixels::spin_until([this] { return first_line_marked(); }));
        const std::int64_t marked_us = g_get_monotonic_time() - marked_by;
        const std::int64_t with = longest_stall(8000);
        std::cout << "[stall] " << name << ": longest stall " << without / 1000
                  << " ms without spell checking, " << with / 1000 << " ms with it; longest step "
                  << adapter_->longest_step_us() / 1000 << " ms; first line marked after "
                  << marked_us / 1000 << " ms\n";
        EXPECT_LT(adapter_->longest_step_us(), kLongestStepUs);
    }

    bool first_line_marked() const {
        GtkTextIter at;
        gtk_text_buffer_get_start_iter(text(), &at);
        GtkTextIter end = at;
        gtk_text_iter_forward_to_line_end(&end);
        return gtk_text_iter_forward_to_tag_toggle(&at, adapter_->misspelt_tag()) &&
               gtk_text_iter_compare(&at, &end) < 0;
    }
};

TEST_F(SpellLargeTest, TwentyMegabytesOfCodeNeverStallTheMainLoop) {
    measure(repeated(kCode), "c", "20 MB of C");
}

TEST_F(SpellLargeTest, TwentyMegabytesOfProseNeverStallTheMainLoop) {
    measure(repeated(kProse), nullptr, "20 MB of prose");
}

} // namespace
