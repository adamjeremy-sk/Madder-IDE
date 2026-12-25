// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fixture of the tests of Merge: real tabs, a real file, the real controller, and what a person
// and another program do.

#pragma once

#include <gtest/gtest.h>

#include <memory>
#include <optional>
#include <string>

#include "read_back_test_util.h"
#include "ui/editor_page.h"

namespace merge_test {

using namespace read_back_test; // NOLINT: the names of the fixture

inline constexpr const char* kBase = "1\n2\n3\n4\n5\n6\n7\n8\n9\n";

class MergeTest : public ReadBackTest {
protected:
    // A document of nine lines, saved, with the controller watching it.
    void SetUp() override {
        ReadBackTest::SetUp();
        if (IsSkipped()) {
            return;
        }
        settings_ = std::make_unique<vermilion::SettingsFile>(folder_ + "/settings.ini");
        host_ = std::make_unique<vermilion::ui::TabsExternalHost>(
            parent_, *tabs_, *settings_,
            [this](const std::string& text) { messages_.push_back(text); },
            [this](DocumentId) { ++diffs_; }, [this](DocumentId id) { saves_->save(id); });
        external_ = std::make_unique<vermilion::ui::ExternalChangeController>(
            list_, *host_, std::make_unique<vermilion::ui::GlibTimer>());
        gtk_text_buffer_set_text(buffer(), kBase, -1);
        keep_right();
        ASSERT_TRUE(save_and_wait());
    }

    vermilion::ui::EditorPage* page() const { return tabs_->editor(id_); }
    std::string text() const { return page()->text(); }
    bool modified() const { return list_.find(id_)->modified; }

    // Replaces line `line` (from 0) of the text in the tab.
    void type_over(int line, const std::string& words) {
        GtkTextIter begin;
        GtkTextIter end;
        gtk_text_buffer_get_iter_at_line(buffer(), &begin, line);
        end = begin;
        if (gtk_text_iter_ends_line(&end) == FALSE) {
            gtk_text_iter_forward_to_line_end(&end);
        }
        gtk_text_buffer_begin_user_action(buffer());
        gtk_text_buffer_delete(buffer(), &begin, &end);
        gtk_text_buffer_insert(buffer(), &begin, words.c_str(), -1);
        gtk_text_buffer_end_user_action(buffer());
    }

    // Another program writes the file, and the bar comes.
    void others_write(const std::string& bytes) {
        write_file(path_, bytes);
        vermilion::ui::EditorPage* shown = page();
        shown->hide_banner();
        external_->check(id_);
        ASSERT_TRUE(pump_until([shown] { return shown->banner_visible(); }));
    }

    // Saves over what another program wrote, and waits for the save's own end, which comes a moment
    // after the page is no longer busy: until then another save is refused.
    void save_anyway() {
        std::optional<bool> saved;
        saves_->save(id_, [&saved](bool ok) { saved = ok; });
        press("Save Anyway");
        ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
    }

    GtkWidget* merge_button() const {
        GtkWidget* button = button_in(page()->widget(), "Merge");
        return button != nullptr && gtk_widget_get_visible(button) != FALSE ? button : nullptr;
    }

    void merge() {
        ASSERT_TRUE(pump_until([this] { return !external_->busy(); }));
        messages_.clear();
        ASSERT_NE(merge_button(), nullptr);
        g_signal_emit_by_name(merge_button(), "clicked");
        ASSERT_TRUE(pump_until([this] { return !messages_.empty() && !external_->busy(); }));
        EXPECT_FALSE(page()->busy());
    }

    void type(const std::string& words) {
        gtk_text_buffer_begin_user_action(buffer());
        gtk_text_buffer_insert_at_cursor(buffer(), words.c_str(), -1);
        gtk_text_buffer_end_user_action(buffer());
    }

    // The bar says that the file changed, and a save asks before it writes over it.
    void expect_a_question(const std::string& note) {
        const std::string disk = read_file(path_);
        EXPECT_TRUE(pump_until([this] { return page()->banner_visible() && !external_->busy(); }))
            << note;
        saves_->save(id_);
        press("Cancel");
        EXPECT_TRUE(pump_until([this] { return !page()->busy(); })) << note;
        EXPECT_EQ(read_file(path_), disk) << note;
    }

    int diffs_ = 0;
};

} // namespace merge_test
