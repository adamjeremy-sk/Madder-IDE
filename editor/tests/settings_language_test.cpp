// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Appearance tab in another language, on a real display (the test skips without one).

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>

#include <clocale>
#include <cstdlib>
#include <string>

#include "core/editor_settings.h"
#include "core/translate.h"
#include "ui/settings_page_appearance.h"

namespace {

using vermilion::ui::AppearancePage;

// The widget after the drop-down of languages, or null.
GtkWidget* beside_the_languages(const AppearancePage& page) {
    return gtk_widget_get_next_sibling(page.language_dropdown());
}

TEST(SettingsLanguageTest, ATranslationNamesThePlaceToReportAWrongOne) {
    setenv("LOCPATH", VERMILION_TEST_LOCALES, 1);
    setenv("LC_ALL", "de_DE.UTF-8", 1);
    unsetenv("LANGUAGE");
    if (std::setlocale(LC_ALL, "") == nullptr) {
        GTEST_SKIP() << "no German locale: the package locales is not installed";
    }
    if (!gtk_init_check()) {
        GTEST_SKIP() << "no display";
    }
    vermilion::start_translations(VERMILION_TEST_TRANSLATIONS, "ru");
    EXPECT_TRUE(vermilion::translated());
    GtkWidget* window = gtk_window_new();
    AppearancePage russian;
    gtk_window_set_child(GTK_WINDOW(window), russian.widget());
    GtkWidget* link = beside_the_languages(russian);
    ASSERT_TRUE(GTK_IS_LINK_BUTTON(link));
    EXPECT_EQ(std::string(gtk_link_button_get_uri(GTK_LINK_BUTTON(link))),
              "https://github.com/adamjeremy-sk/Vermilion-Editor/issues/new");
    vermilion::EditorSettings settings; // the row still shows and stores the choice
    settings.language = "fr";
    russian.load(settings);
    settings.language.clear();
    russian.store(settings);
    EXPECT_EQ(settings.language, "fr");
    gtk_window_destroy(GTK_WINDOW(window));

    vermilion::start_translations(VERMILION_TEST_TRANSLATIONS, "en");
    EXPECT_FALSE(vermilion::translated());
    GtkWidget* english_window = gtk_window_new();
    AppearancePage english;
    gtk_window_set_child(GTK_WINDOW(english_window), english.widget());
    EXPECT_FALSE(GTK_IS_LINK_BUTTON(beside_the_languages(english)));
    gtk_window_destroy(GTK_WINDOW(english_window));
}

} // namespace
