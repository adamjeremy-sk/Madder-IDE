// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Helpers of the spell checking display tests: Enchant's folder, the cache folder, a window with an
// editor text view, a checker, and the words a buffer has marked.

#pragma once

#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <filesystem>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <vector>

#include "diff_pixels.h"
#include "spell_test_enchant.h"
#include "ui/editor_text_view.h"
#include "ui/gtkx/string.h"
#include "ui/spell_adapter.h"
#include "ui/spell_checker.h"

namespace spell_test {

inline bool g_display = false;
inline std::string g_cache_root; // XDG_CACHE_HOME of the suite, before GTK starts

// Each suite gets a cache folder of its own (GTK and the GL driver write there, never into the
// person's ~/.cache), and each test a folder for Enchant (spell_test_enchant.h) and Vermilion's
// list; the tests skip without a display.
class SpellDisplayTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        g_autofree char* cache = g_dir_make_tmp("vermilion-spell-cache-XXXXXX", nullptr);
        if (cache != nullptr) {
            g_cache_root = cache;
            g_setenv("XDG_CACHE_HOME", cache, TRUE);
        }
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
        }
    }

    static void TearDownTestSuite() {
        std::error_code ec;
        std::filesystem::remove_all(g_cache_root, ec);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        g_autofree char* made = g_dir_make_tmp("vermilion-spell-view-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        root_ = made;
        use_test_enchant(root_ + "/enchant");
        checker_ = std::make_unique<vermilion::ui::SpellChecker>(
            root_ + "/vermilion/words.txt",
            std::vector<std::string>{"en_US.UTF-8", "en_US", "en", "C"});
        vermilion::ui::SpellOptions options;
        options.check = true;
        checker_->set_options(options);
    }

    void TearDown() override {
        adapter_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(GTK_WINDOW(window_));
        }
        checker_.reset();
        leave_test_enchant();
        std::error_code ec;
        std::filesystem::remove_all(root_, ec);
    }

    // A window `width` by `height` with an editor text view showing `text` in the language `id`
    // (nullptr: plain text), drawn; then, with `attach`, the adapter.
    void show(const std::string& text, const char* id, int width = 600, int height = 400,
              bool attach = true) {
        window_ = gtk_window_new();
        gtk_window_set_default_size(GTK_WINDOW(window_), width, height);
        buffer_ = gtk_source_buffer_new(nullptr);
        if (id != nullptr) {
            gtk_source_buffer_set_language(buffer_,
                                           gtk_source_language_manager_get_language(
                                               gtk_source_language_manager_get_default(), id));
        }
        gtk_text_buffer_set_text(GTK_TEXT_BUFFER(buffer_), text.c_str(),
                                 static_cast<int>(text.size()));
        view_ = vermilion::ui::editor_text_view_new(buffer_);
        g_object_unref(buffer_); // the view holds it
        gtk_text_view_set_monospace(GTK_TEXT_VIEW(view_), TRUE);
        GtkWidget* scrolled = gtk_scrolled_window_new();
        gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), view_);
        gtk_window_set_child(GTK_WINDOW(window_), scrolled);
        gtk_window_present(GTK_WINDOW(window_));
        diff_pixels::wait_drawn(view_);
        if (attach) {
            adapter_ = std::make_unique<vermilion::ui::SpellAdapter>(buffer_, view_, *checker_,
                                                                     [this] { return busy_; });
        }
    }

    // Runs the main loop until the adapter has nothing left to do (at most ten seconds).
    bool settle() {
        return diff_pixels::spin_until([this] { return adapter_->settled(); });
    }

    GtkTextBuffer* text() const { return GTK_TEXT_BUFFER(buffer_); }

    // The marked words, in their order.
    std::vector<std::string> marked() const {
        std::vector<std::string> words;
        GtkTextTag* tag = adapter_->misspelt_tag();
        GtkTextIter at;
        gtk_text_buffer_get_start_iter(text(), &at);
        if (!gtk_text_iter_starts_tag(&at, tag) && !gtk_text_iter_forward_to_tag_toggle(&at, tag)) {
            return words;
        }
        do {
            GtkTextIter end = at;
            gtk_text_iter_forward_to_tag_toggle(&end, tag);
            words.push_back(vermilion::gtkx::take_string(gtk_text_iter_get_slice(&at, &end)));
            at = end;
        } while (gtk_text_iter_forward_to_tag_toggle(&at, tag));
        return words;
    }

    // Replaces the characters [from, to) with `with`, as one edit after the other.
    void replace(int from, int to, const char* with) {
        GtkTextIter start;
        GtkTextIter end;
        gtk_text_buffer_get_iter_at_offset(text(), &start, from);
        gtk_text_buffer_get_iter_at_offset(text(), &end, to);
        gtk_text_buffer_delete(text(), &start, &end);
        gtk_text_buffer_get_iter_at_offset(text(), &start, from);
        gtk_text_buffer_insert(text(), &start, with, -1);
    }

    std::string root_;
    std::unique_ptr<vermilion::ui::SpellChecker> checker_;
    GtkWidget* window_ = nullptr;       // owned by GTK; destroyed by TearDown()
    GtkSourceBuffer* buffer_ = nullptr; // owned by the view
    GtkWidget* view_ = nullptr;         // owned by the window
    bool busy_ = false;
    std::unique_ptr<vermilion::ui::SpellAdapter> adapter_;
};

} // namespace spell_test
