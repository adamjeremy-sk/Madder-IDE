// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the spelling rows of the Editor tab on a real display (the tests skip without one): the
// check boxes, the language drop-down or the words that no dictionary is installed, and what is
// stored back.

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

#include "core/editor_settings.h"
#include "ui/settings_page_editor.h"

namespace {

using vermilion::default_settings;
using vermilion::EditorSettings;
using vermilion::ui::EditorSettingsPage;

bool g_display = false;

class SpellingSettingsPageTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() { g_display = gtk_init_check(); }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
    }

    void TearDown() override {
        page_.reset();
        if (window_ != nullptr) {
            gtk_window_destroy(window_);
        }
    }

    // The page with `languages` installed, in a window, changes counted.
    void make(std::vector<std::string> languages) {
        window_ = GTK_WINDOW(gtk_window_new()); // toplevel; destroyed in TearDown
        page_ = std::make_unique<EditorSettingsPage>(std::move(languages));
        gtk_window_set_child(window_, page_->widget());
        page_->set_changed([this] { ++changes_; });
    }

    // The entries of the language drop-down.
    std::vector<std::string> entries() const {
        GListModel* model = gtk_drop_down_get_model(GTK_DROP_DOWN(page_->language_dropdown()));
        std::vector<std::string> out;
        for (guint i = 0; i < g_list_model_get_n_items(model); ++i) {
            out.emplace_back(gtk_string_list_get_string(GTK_STRING_LIST(model), i));
        }
        return out;
    }

    guint selected() const {
        return gtk_drop_down_get_selected(GTK_DROP_DOWN(page_->language_dropdown()));
    }

    static bool active(GtkWidget* check) {
        return gtk_check_button_get_active(GTK_CHECK_BUTTON(check)) != FALSE;
    }

    GtkWindow* window_ = nullptr;
    std::unique_ptr<EditorSettingsPage> page_;
    int changes_ = 0;
};

TEST_F(SpellingSettingsPageTest, TheDefaultsShowOffSystemAndBothLists) {
    make({"en_GB", "en_US"});
    page_->load(default_settings());
    EXPECT_FALSE(active(page_->spelling_check()));
    EXPECT_TRUE(active(page_->vermilion_words_check()));
    EXPECT_TRUE(active(page_->personal_words_check()));
    EXPECT_EQ(entries(), (std::vector<std::string>{"System", "en_GB", "en_US"}));
    EXPECT_EQ(selected(), 0u);
    EXPECT_EQ(page_->no_dictionary_label(), nullptr);
    EXPECT_EQ(changes_, 0);
}

TEST_F(SpellingSettingsPageTest, EveryControlIsStoredBack) {
    make({"en_GB", "en_US"});
    page_->load(default_settings());
    gtk_check_button_set_active(GTK_CHECK_BUTTON(page_->spelling_check()), TRUE);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(page_->vermilion_words_check()), FALSE);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(page_->personal_words_check()), FALSE);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(page_->language_dropdown()), 2);
    EXPECT_EQ(changes_, 4);
    EditorSettings settings = default_settings();
    settings.tab_width = 8;
    page_->store(settings);
    EXPECT_TRUE(settings.check_spelling);
    EXPECT_FALSE(settings.spelling_vermilion_words);
    EXPECT_FALSE(settings.spelling_personal_words);
    EXPECT_EQ(settings.spelling_language, "en_US");
    EXPECT_EQ(settings.tab_width, 4); // the tab's own drop-down was at 4
    gtk_drop_down_set_selected(GTK_DROP_DOWN(page_->language_dropdown()), 0);
    page_->store(settings);
    EXPECT_EQ(settings.spelling_language, "");
}

TEST_F(SpellingSettingsPageTest, LoadShowsTheSettingsAndIsNoChange) {
    make({"en_GB", "en_US"});
    EditorSettings settings = default_settings();
    settings.check_spelling = true;
    settings.spelling_language = "en_GB";
    settings.spelling_personal_words = false;
    page_->load(settings);
    EXPECT_TRUE(active(page_->spelling_check()));
    EXPECT_FALSE(active(page_->personal_words_check()));
    EXPECT_EQ(selected(), 1u);
    EXPECT_EQ(changes_, 0);
}

TEST_F(SpellingSettingsPageTest, ALanguageThatIsNotInstalledIsKept) {
    make({"en_US"});
    EditorSettings settings = default_settings();
    settings.spelling_language = "fr_FR";
    page_->load(settings);
    page_->load(settings); // a second open adds it once
    EXPECT_EQ(entries(), (std::vector<std::string>{"System", "en_US", "fr_FR"}));
    EXPECT_EQ(selected(), 2u);
    EditorSettings stored = default_settings();
    page_->store(stored);
    EXPECT_EQ(stored.spelling_language, "fr_FR");
}

TEST_F(SpellingSettingsPageTest, WithoutADictionaryTheRowSaysSoAndKeepsTheLanguage) {
    make({});
    ASSERT_NE(page_->no_dictionary_label(), nullptr);
    EXPECT_EQ(page_->language_dropdown(), nullptr);
    EXPECT_STREQ(gtk_label_get_text(GTK_LABEL(page_->no_dictionary_label())),
                 "No dictionary is installed");
    EditorSettings settings = default_settings();
    settings.spelling_language = "en_GB";
    page_->load(settings);
    EditorSettings stored = default_settings();
    page_->store(stored);
    EXPECT_EQ(stored.spelling_language, "en_GB");
}

} // namespace
