// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the spelling adapter on a real buffer and view (they skip without a display): the words
// marked in C, Python, Markdown and plain text, edits, stale results, switches and the next word.

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "spell_test_util.h"
#include "ui/spell_regions.h"

namespace {

using spell_test::SpellDisplayTest;
using vermilion::SpellRules;
using vermilion::ui::SpellOptions;

using Words = std::vector<std::string>;

const char kC[] = "// This coment has a mispeled word, printf and gtk_widget_show.\n"
                  "int mispeledVariable = 0;\n"
                  "/* blok comment: snake_case_name, CamelCase, https://exmaple.com/pth TODO: "
                  "fixx this */\n"
                  "const char *s = \"Hello wrold\\nWorld, %s fiels: {count} itmes, don't\";\n"
                  "#include \"mispeled_header.h\"\n";

class SpellAdapterTest : public SpellDisplayTest {};

TEST_F(SpellAdapterTest, InCOnlyCommentsAndStringsAreCheckedByTheCodeRules) {
    show(kC, "c");
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(),
              (Words{"coment", "mispeled", "printf", "blok", "fixx", "wrold", "fiels", "itmes"}));
}

TEST_F(SpellAdapterTest, InPythonTheFunctionNameIsCode) {
    show("# A coment\ndef pythn(x):\n    return \"a strng\" + x  # anothr\n", "python");
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), (Words{"coment", "strng", "anothr"}));
}

TEST_F(SpellAdapterTest, InMarkdownTheProseIsCheckedButNotTheCode) {
    show("# A heding\nSome txt with `inline cod` and a [lnk](http://x.org/y).\n\n"
         "```\ncode blok\n```\n",
         "markdown");
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), (Words{"heding", "txt", "lnk"}));
}

TEST_F(SpellAdapterTest, PlainTextIsAllCheckedByTheTextRules) {
    show("Plain txt with erors, snake_case and CamelCase.\n", nullptr);
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), (Words{"txt", "erors", "CamelCase"}));
}

TEST_F(SpellAdapterTest, TheRulesFollowTheLanguagesSection) {
    show("x", nullptr);
    EXPECT_EQ(vermilion::ui::spell_rules_of(buffer_), SpellRules::Text);
    GtkSourceLanguageManager* languages = gtk_source_language_manager_get_default();
    const std::vector<std::pair<const char*, SpellRules>> cases = {
        {"c", SpellRules::Code},        {"python", SpellRules::Code}, {"sh", SpellRules::Code},
        {"markdown", SpellRules::Text}, {"json", SpellRules::Text},   {"xml", SpellRules::Text}};
    for (const auto& [id, rules] : cases) {
        gtk_source_buffer_set_language(buffer_,
                                       gtk_source_language_manager_get_language(languages, id));
        EXPECT_EQ(vermilion::ui::spell_rules_of(buffer_), rules) << id;
    }
}

TEST_F(SpellAdapterTest, AnEditIsCheckedAgainAfterThePause) {
    show("Hello wrold and more\n", nullptr);
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), (Words{"wrold"}));
    replace(6, 11, "world");
    replace(16, 20, "mroe");
    EXPECT_FALSE(adapter_->settled());
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), (Words{"mroe"}));
}

TEST_F(SpellAdapterTest, AResultForTextThatChangedSinceIsDropped) {
    show("Hello wrold here\n", nullptr);
    ASSERT_TRUE(diff_pixels::spin_until([this] { return adapter_->sending(); }));
    replace(6, 11, "world"); // while its piece is on the worker
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{});
}

TEST_F(SpellAdapterTest, AResultOfAnOldLanguageIsDropped) {
    show("// a coment\n", "c");
    ASSERT_TRUE(diff_pixels::spin_until([this] { return adapter_->sending(); }));
    gtk_source_buffer_set_language(buffer_, nullptr); // now plain text: "a" is checked too
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{"coment"});
    EXPECT_EQ(adapter_->language(), "en_US");
}

TEST_F(SpellAdapterTest, TurningCheckingOffTakesTheMarksAway) {
    show("Hello wrold\n", nullptr);
    ASSERT_TRUE(settle());
    EXPECT_TRUE(adapter_->checking());
    EXPECT_FALSE(adapter_->has_own_choice());
    adapter_->set_checking(false);
    EXPECT_TRUE(adapter_->has_own_choice());
    EXPECT_FALSE(adapter_->checking());
    EXPECT_EQ(marked(), Words{});
    EXPECT_FALSE(adapter_->settled());
    // Its own choice wins over Settings from now on.
    SpellOptions options = checker_->options();
    options.language = "en_US";
    checker_->set_options(options);
    EXPECT_FALSE(adapter_->checking());
    adapter_->set_checking(true);
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{"wrold"});
}

TEST_F(SpellAdapterTest, WithoutAChoiceOfItsOwnTheDocumentFollowsSettings) {
    SpellOptions off = checker_->options();
    off.check = false;
    checker_->set_options(off);
    show("Hello wrold\n", nullptr);
    EXPECT_FALSE(adapter_->checking());
    diff_pixels::spin(300);
    EXPECT_EQ(marked(), Words{});
    EXPECT_FALSE(adapter_->settled());
    SpellOptions on = off;
    on.check = true;
    checker_->set_options(on);
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{"wrold"});
    checker_->set_options(off);
    EXPECT_EQ(marked(), Words{});
}

TEST_F(SpellAdapterTest, IgnoreAllAndAddTakeTheWordsMarksAwayAtOnce) {
    show("Wrold wrold WROLD and teh, teh.\n", nullptr);
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), (Words{"Wrold", "wrold", "WROLD", "teh", "teh"}));
    checker_->ignore_all("wrold");
    EXPECT_EQ(marked(), (Words{"teh", "teh"}));
    ASSERT_TRUE(checker_->add_to_vermilion("teh").is_ok());
    EXPECT_EQ(marked(), Words{});
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{});
}

TEST_F(SpellAdapterTest, TheNextAndPreviousMisspeltWordGoRoundTheEnds) {
    show("one wrold two teh three fiels four\n", nullptr);
    ASSERT_TRUE(settle());
    GtkTextIter at;
    GtkTextIter start;
    GtkTextIter end;
    const auto word = [&] {
        return vermilion::gtkx::take_string(gtk_text_iter_get_slice(&start, &end));
    };
    gtk_text_buffer_get_start_iter(text(), &at);
    ASSERT_TRUE(adapter_->next_misspelt(at, true, &start, &end));
    EXPECT_EQ(word(), "wrold");
    ASSERT_TRUE(adapter_->next_misspelt(start, true, &start, &end)); // from inside the word
    EXPECT_EQ(word(), "teh");
    ASSERT_TRUE(adapter_->next_misspelt(end, true, &start, &end)); // from just after it
    EXPECT_EQ(word(), "fiels");
    ASSERT_TRUE(adapter_->next_misspelt(end, true, &start, &end)); // round the end
    EXPECT_EQ(word(), "wrold");
    ASSERT_TRUE(adapter_->next_misspelt(start, false, &start, &end)); // round the start
    EXPECT_EQ(word(), "fiels");
    ASSERT_TRUE(adapter_->next_misspelt(start, false, &start, &end));
    EXPECT_EQ(word(), "teh");
    gtk_text_buffer_get_iter_at_offset(text(), &at, 15);
    ASSERT_TRUE(adapter_->misspelt_at(at, &start, &end));
    EXPECT_EQ(word(), "teh");
    gtk_text_buffer_get_iter_at_offset(text(), &at, 17); // just after its last letter
    ASSERT_TRUE(adapter_->misspelt_at(at, &start, &end));
    EXPECT_EQ(word(), "teh");
    gtk_text_buffer_get_iter_at_offset(text(), &at, 1);
    EXPECT_FALSE(adapter_->misspelt_at(at, &start, &end));
    adapter_->set_checking(false);
    EXPECT_FALSE(adapter_->next_misspelt(at, true, &start, &end));
}

TEST_F(SpellAdapterTest, ABusyPageIsCheckedOnceItIsNoLongerBusy) {
    busy_ = true;
    show("Hello wrold\n", nullptr);
    diff_pixels::spin(500);
    EXPECT_EQ(marked(), Words{});
    busy_ = false;
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{"wrold"});
}

TEST_F(SpellAdapterTest, ADocumentsOwnLanguageThatIsNotInstalledFallsBack) {
    show("Hello wrold\n", nullptr);
    adapter_->set_language("xx_YY");
    EXPECT_EQ(adapter_->own_language(), "xx_YY");
    EXPECT_EQ(adapter_->language(), "en_US");
    ASSERT_TRUE(settle());
    EXPECT_EQ(marked(), Words{"wrold"});
}

} // namespace
