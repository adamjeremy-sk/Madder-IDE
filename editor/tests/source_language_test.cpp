// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the language guessed from a file's name (no display needed): extensions and whole names
// with and without a path, a name that only its content type finds, and the names of plain text.

#include "ui/source_language.h"

#include <glib.h>
#include <gtest/gtest.h>
#include <gtksourceview/gtksource.h>

#include <string>

namespace {

using vermilion::ui::guess_source_language;

// The id of the language guessed for `file` ("cpp"); empty for none.
std::string id_of(const std::string& file) {
    GtkSourceLanguage* language = guess_source_language(file); // borrowed
    return language != nullptr ? gtk_source_language_get_id(language) : "";
}

void count_criticals(const gchar*, GLogLevelFlags, const gchar*, gpointer data) {
    ++*static_cast<int*>(data);
}

class SourceLanguage : public ::testing::Test {
protected:
    static void SetUpTestSuite() { gtk_source_init(); }
};

TEST_F(SourceLanguage, AnExtensionGivesItsLanguageWithOrWithoutAPath) {
    EXPECT_EQ(id_of("main.cpp"), "cpp");
    EXPECT_EQ(id_of("/home/adam/Projects/vermilion/src/ui/main.cpp"), "cpp");
    EXPECT_EQ(id_of("../include/a.h"), "chdr");
    EXPECT_EQ(id_of("/tmp/README.md"), "markdown");
}

TEST_F(SourceLanguage, AWholeNameCountsWithOrWithoutAPath) {
    EXPECT_EQ(id_of("CMakeLists.txt"), "cmake");
    EXPECT_EQ(id_of("/home/adam/Projects/vermilion/CMakeLists.txt"), "cmake");
    EXPECT_EQ(id_of("/srv/app/Dockerfile"), "docker");
    EXPECT_EQ(id_of("/home/adam/.bashrc"), "sh");
    EXPECT_EQ(id_of("/home/adam/Projects/tool/meson.build"), "meson");
}

TEST_F(SourceLanguage, ANameThatOnlyItsContentTypeFindsCounts) {
    EXPECT_EQ(id_of("Makefile"), "makefile");
    EXPECT_EQ(id_of("/home/adam/Projects/tool/Makefile"), "makefile");
}

TEST_F(SourceLanguage, OtherNamesArePlainText) {
    EXPECT_EQ(id_of("notes.txt"), "");
    EXPECT_EQ(id_of("/tmp/x.unknownext"), "");
    EXPECT_EQ(id_of("/home/adam/script"), "");
    EXPECT_EQ(id_of("/a/folder/"), "");
}

TEST_F(SourceLanguage, AnEmptyNameIsPlainTextWithoutACritical) {
    int criticals = 0;
    const guint handler =
        g_log_set_handler("GtkSourceView", G_LOG_LEVEL_CRITICAL, &count_criticals, &criticals);
    EXPECT_EQ(guess_source_language(""), nullptr);
    g_log_remove_handler("GtkSourceView", handler);
    EXPECT_EQ(criticals, 0);
}

} // namespace
