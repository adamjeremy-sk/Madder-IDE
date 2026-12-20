// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the checker over Enchant 2 with a real dictionary (hunspell-en-us: a missing one fails
// them): the languages, the dictionary, the pool and the checker's lists, Add and Ignore All.

#include <gtest/gtest.h>

#include <glib.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include "core/spell_word_list.h"
#include "spell_test_enchant.h"
#include "ui/spell_checker.h"
#include "ui/spell_dictionary.h"
#include "ui/spell_pool.h"

namespace {

namespace fs = std::filesystem;

using vermilion::Status;
using vermilion::WordList;
using vermilion::ui::installed_spell_languages;
using vermilion::ui::SpellChecker;
using vermilion::ui::SpellDictionary;
using vermilion::ui::SpellOptions;
using vermilion::ui::SpellPool;
using vermilion::ui::SpellWords;

// Each test gets its own folder for Enchant's personal lists (ENCHANT_CONFIG_DIR, which Enchant
// reads at every request), with hunspell first and aspell's home there (spell_test_enchant.h), and
// for Vermilion's list, removed afterwards.
class SpellCheckerTest : public ::testing::Test {
protected:
    void SetUp() override {
        g_autofree char* made = g_dir_make_tmp("vermilion-spell-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        root_ = made;
        enchant_ = root_ + "/enchant";
        list_ = root_ + "/vermilion/words.txt";
        spell_test::use_test_enchant(enchant_);
    }

    void TearDown() override {
        spell_test::leave_test_enchant();
        std::error_code ec;
        fs::remove_all(root_, ec);
    }

    std::string text(const std::string& path) const {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream all;
        all << in.rdbuf();
        return all.str();
    }

    // A hunspell dictionary of the test's own, under the tag en_ZZ and holding "hello" and
    // "zyxquill", in Enchant's folder for the user's hunspell dictionaries
    // (<ENCHANT_CONFIG_DIR>/hunspell, read before the system's by Enchant 2.3 and 2.8): a second
    // tag that needs no dictionary of the machine's. Since Enchant 2.8.7 a tag is matched to a
    // dictionary of exactly that name, so "en" is not served by en_US.dic (Ubuntu 26.10).
    std::string own_dictionary() const {
        fs::create_directories(enchant_ + "/hunspell");
        std::ofstream(enchant_ + "/hunspell/en_ZZ.aff") << "SET UTF-8\n";
        std::ofstream(enchant_ + "/hunspell/en_ZZ.dic") << "2\nhello\nzyxquill\n";
        return "en_ZZ";
    }

    // A checker on this test's list, with the options given and en_US as the system's language.
    std::unique_ptr<SpellChecker> checker(const SpellOptions& options) const {
        auto made = std::make_unique<SpellChecker>(
            list_, std::vector<std::string>{"en_US.UTF-8", "en_US", "en", "C"});
        made->set_options(options);
        return made;
    }

    std::string root_;
    std::string enchant_;
    std::string list_;
};

SpellOptions on() {
    SpellOptions options;
    options.check = true;
    return options;
}

TEST_F(SpellCheckerTest, TheEnglishDictionaryIsInstalled) {
    const std::vector<std::string> tags = installed_spell_languages();
    EXPECT_NE(std::find(tags.begin(), tags.end(), "en_US"), tags.end());
    EXPECT_TRUE(std::is_sorted(tags.begin(), tags.end()));
    EXPECT_EQ(std::adjacent_find(tags.begin(), tags.end()), tags.end());
}

TEST_F(SpellCheckerTest, TheDictionaryKnowsWordsAndOffersCorrections) {
    const auto dictionary = SpellDictionary::open("en_US");
    ASSERT_NE(dictionary, nullptr);
    EXPECT_EQ(dictionary->tag(), "en_US");
    EXPECT_TRUE(dictionary->knows("hello", true));
    EXPECT_TRUE(dictionary->knows("Hello", false));
    EXPECT_TRUE(dictionary->knows("don't", true));
    EXPECT_TRUE(dictionary->knows("don\u2019t", true));
    EXPECT_FALSE(dictionary->knows("wrold", true));
    EXPECT_FALSE(dictionary->knows("printf", true));
    // Not UTF-8, or empty: never marked, and never given to Enchant, which would refuse it with a
    // critical warning (made fatal here).
    const GLogLevelFlags fatal = g_log_set_always_fatal(
        static_cast<GLogLevelFlags>(G_LOG_FATAL_MASK | G_LOG_LEVEL_CRITICAL));
    EXPECT_TRUE(dictionary->knows("wr\xffld", true));
    EXPECT_TRUE(dictionary->knows("", true));
    EXPECT_TRUE(dictionary->corrections("wr\xffld", 5, true).empty());
    dictionary->add_to_personal("");
    g_log_set_always_fatal(fatal);
    const std::vector<std::string> fixes = dictionary->corrections("wrold", 5, true);
    ASSERT_FALSE(fixes.empty());
    EXPECT_LE(fixes.size(), 5u);
    EXPECT_NE(std::find(fixes.begin(), fixes.end(), "world"), fixes.end());
    EXPECT_EQ(dictionary->corrections("coment", 2, true).size(), 2u);
    EXPECT_TRUE(dictionary->corrections("coment", 0, true).empty());
}

TEST_F(SpellCheckerTest, TheKeptAnswersAreForgottenAllAtOnceWhenThereAreTooMany) {
    const auto dictionary = SpellDictionary::open("en_US");
    ASSERT_NE(dictionary, nullptr);
    char word[16];
    for (std::size_t i = 0; i < SpellDictionary::kKeptAnswers; ++i) {
        g_snprintf(word, sizeof word, "q%zux", i);
        dictionary->knows(word, true);
    }
    EXPECT_EQ(dictionary->kept(), SpellDictionary::kKeptAnswers);
    EXPECT_TRUE(dictionary->knows("hello", true));
    EXPECT_EQ(dictionary->kept(), 1u);
}

TEST_F(SpellCheckerTest, NoDictionaryForAnUnknownLanguage) {
    EXPECT_EQ(SpellDictionary::open("xx_YY"), nullptr);
    EXPECT_EQ(SpellDictionary::open("../x"), nullptr);
    EXPECT_EQ(SpellDictionary::open(""), nullptr);
}

TEST_F(SpellCheckerTest, ThePersonalListCountsOnlyWhenItIsOn) {
    const auto dictionary = SpellDictionary::open("en_US");
    ASSERT_NE(dictionary, nullptr);
    EXPECT_FALSE(dictionary->knows("Zyxquill", true));
    dictionary->add_to_personal("Zyxquill");
    EXPECT_TRUE(dictionary->knows("Zyxquill", true));
    EXPECT_FALSE(dictionary->knows("Zyxquill", false));
    EXPECT_EQ(text(enchant_ + "/en_US.dic"), "Zyxquill\n");
    // A dictionary opened later reads the list too, and leaves it out the same way.
    const auto later = SpellDictionary::open("en_US");
    EXPECT_TRUE(later->knows("Zyxquill", true));
    EXPECT_FALSE(later->knows("Zyxquill", false));
    // A correction that only the personal list holds is offered only when it is on.
    later->add_to_personal("Zyxquillo");
    const std::vector<std::string> with = later->corrections("Zyxquilla", 5, true);
    const std::vector<std::string> without = later->corrections("Zyxquilla", 5, false);
    EXPECT_NE(std::find(with.begin(), with.end(), "Zyxquillo"), with.end());
    EXPECT_EQ(std::find(without.begin(), without.end(), "Zyxquillo"), without.end());
}

TEST_F(SpellCheckerTest, ThePoolLendsADictionaryToOneThreadAtATime) {
    const std::string own = own_dictionary();
    const auto pool = std::make_shared<SpellPool>();
    {
        SpellPool::Lease first = pool->take("en_US");
        SpellPool::Lease second = pool->take("en_US");
        ASSERT_TRUE(first);
        ASSERT_TRUE(second);
        EXPECT_NE(first.get(), second.get());
        EXPECT_EQ(pool->opened(), 2u);
        EXPECT_EQ(pool->idle(), 0u);
    }
    EXPECT_EQ(pool->idle(), 2u);
    {
        SpellPool::Lease again = pool->take("en_US");
        EXPECT_EQ(pool->opened(), 2u);
        EXPECT_EQ(pool->idle(), 1u);
        SpellPool::Lease other = pool->take(own); // another tag: never one of en_US's
        ASSERT_TRUE(other);
        EXPECT_EQ(other->tag(), own);
        EXPECT_TRUE(other->knows("zyxquill", false)); // the test's own dictionary, not en_US
        EXPECT_FALSE(other->knows("world", false));
        EXPECT_EQ(pool->opened(), 3u);
        SpellPool::Lease moved;
        moved = std::move(other);
        EXPECT_EQ(moved->tag(), own);
    }
    EXPECT_EQ(pool->idle(), 3u);
    EXPECT_FALSE(pool->take("xx_YY"));
    EXPECT_EQ(pool->opened(), 3u);
}

TEST_F(SpellCheckerTest, ThreadsCheckAtTheSameTimeWithADictionaryEach) {
    const auto pool = std::make_shared<SpellPool>();
    std::vector<int> wrong(4, 0);
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([pool, &wrong, t] {
            SpellPool::Lease lease = pool->take("en_US");
            for (int i = 0; i < 2000; ++i) {
                const bool good = lease->knows(i % 2 == 0 ? "hello" : "wrold", true);
                wrong[static_cast<std::size_t>(t)] += (good != (i % 2 == 0)) ? 1 : 0;
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    EXPECT_EQ(wrong, (std::vector<int>{0, 0, 0, 0}));
    EXPECT_EQ(pool->idle(), pool->opened());
}

TEST_F(SpellCheckerTest, TheLanguageIsTheDocumentsThenSettingsThenTheSystems) {
    auto spell_owner = checker(on());
    SpellChecker& spell = *spell_owner;
    EXPECT_EQ(spell.language_for(""), "en_US");
    EXPECT_EQ(spell.language_for("en_US"), "en_US");
    EXPECT_EQ(spell.language_for("xx_YY"), "en_US");
    SpellOptions options = on();
    options.language = "xx_YY";
    spell.set_options(options);
    EXPECT_EQ(spell.language_for(""), "en_US");
}

TEST_F(SpellCheckerTest, VermilionsListIsReadOnlyWhenItsBoxIsOn) {
    fs::create_directories(root_ + "/vermilion");
    std::ofstream(list_) << "Vermilion\n";
    SpellOptions options = on();
    options.vermilion_words = false;
    auto spell_owner = checker(options);
    SpellChecker& spell = *spell_owner;
    EXPECT_FALSE(spell.words()->accepted.accepts("Vermilion"));
    options.vermilion_words = true;
    spell.set_options(options);
    EXPECT_TRUE(spell.words()->accepted.accepts("Vermilion"));
    EXPECT_TRUE(spell.words()->personal);
    // Changed by hand while its box was off: read again when the box is turned on.
    options.vermilion_words = false;
    spell.set_options(options);
    std::ofstream(list_) << "Changed\n";
    options.vermilion_words = true;
    spell.set_options(options);
    EXPECT_TRUE(spell.words()->accepted.accepts("Changed"));
    EXPECT_FALSE(spell.words()->accepted.accepts("Vermilion"));
    options.personal_words = false;
    spell.set_options(options);
    EXPECT_FALSE(spell.words()->personal);
}

TEST_F(SpellCheckerTest, AnUnreadableListCountsAsEmpty) {
    fs::create_directories(list_); // a folder where the list should be
    auto spell_owner = checker(on());
    SpellChecker& spell = *spell_owner;
    EXPECT_TRUE(spell.words()->accepted.empty());
    const Status added = spell.add_to_vermilion("Vermilion");
    EXPECT_FALSE(added.is_ok());
    EXPECT_FALSE(spell.words()->accepted.accepts("Vermilion"));
}

TEST_F(SpellCheckerTest, AddAndIgnoreAllTellTheListenersTheWord) {
    auto spell_owner = checker(on());
    SpellChecker& spell = *spell_owner;
    std::vector<std::string> told;
    const std::size_t number =
        spell.listen([&told](const std::string& word) { told.push_back(word); });
    ASSERT_TRUE(spell.add_to_vermilion("Vermilion").is_ok());
    EXPECT_EQ(text(list_), "Vermilion\n");
    EXPECT_TRUE(spell.words()->accepted.accepts("Vermilion"));
    spell.ignore_all("Qwen");
    EXPECT_TRUE(spell.words()->accepted.accepts("Qwen"));
    spell.add_to_personal("Zyxquill", "en_US");
    EXPECT_TRUE(spell.words()->accepted.accepts("Zyxquill"));
    EXPECT_EQ(text(enchant_ + "/en_US.dic"), "Zyxquill\n");
    SpellOptions options = on();
    options.personal_words = false;
    spell.set_options(options);
    EXPECT_FALSE(spell.words()->accepted.accepts("Zyxquill"));
    EXPECT_TRUE(spell.words()->accepted.accepts("Qwen"));
    spell.set_options(options); // the same options: nobody is told
    spell.forget(number);
    spell.ignore_all("Other");
    EXPECT_EQ(told, (std::vector<std::string>{"Vermilion", "Qwen", "Zyxquill", ""}));
}

TEST_F(SpellCheckerTest, AListenerTakenOutByAnotherIsNotToldAnyMore) {
    auto spell_owner = checker(on());
    SpellChecker& spell = *spell_owner;
    std::vector<std::string> told;
    std::size_t second = 0;
    spell.listen([&](const std::string&) {
        told.push_back("first");
        spell.forget(second);
    });
    second = spell.listen([&](const std::string&) { told.push_back("second"); });
    spell.ignore_all("word");
    EXPECT_EQ(told, (std::vector<std::string>{"first"}));
}

TEST(SpellOptionsOf, TheyAreTheSettingsSpellingFields) {
    vermilion::EditorSettings settings;
    EXPECT_TRUE(vermilion::ui::spell_options_of(settings) == SpellOptions{});
    settings.check_spelling = true;
    settings.spelling_language = "en_GB";
    settings.spelling_vermilion_words = false;
    settings.spelling_personal_words = false;
    const SpellOptions options = vermilion::ui::spell_options_of(settings);
    EXPECT_TRUE(options.check);
    EXPECT_EQ(options.language, "en_GB");
    EXPECT_FALSE(options.vermilion_words);
    EXPECT_FALSE(options.personal_words);
    SpellOptions other = options;
    other.language = "en_US";
    EXPECT_TRUE(other != options);
}

TEST_F(SpellCheckerTest, CorrectionsComeFromTheLanguageGiven) {
    auto spell_owner = checker(on());
    SpellChecker& spell = *spell_owner;
    const std::vector<std::string> fixes = spell.corrections("wrold", "en_US");
    EXPECT_LE(fixes.size(), SpellChecker::kCorrections);
    EXPECT_NE(std::find(fixes.begin(), fixes.end(), "world"), fixes.end());
    EXPECT_TRUE(spell.corrections("wrold", "xx_YY").empty());
}

TEST_F(SpellCheckerTest, InAProjectTheProjectsDictionaryTakesTheListsPlace) {
    fs::create_directories(root_ + "/vermilion");
    std::ofstream(list_) << "Vermilion\n";
    auto spell_owner = checker(on());
    SpellChecker& spell = *spell_owner;
    std::vector<std::string> added;
    spell.set_project_words(WordList::parse("WeatherAPP\n"), [&added](const std::string& word) {
        added.push_back(word);
        return vermilion::ok_status();
    });
    EXPECT_TRUE(spell.in_project());
    EXPECT_TRUE(spell.words()->accepted.accepts("WeatherAPP"));
    EXPECT_FALSE(spell.words()->accepted.accepts("Vermilion"));
    ASSERT_TRUE(spell.add_to_vermilion("Forecast").is_ok());
    EXPECT_EQ(added, (std::vector<std::string>{"Forecast"}));
    EXPECT_TRUE(spell.words()->accepted.accepts("Forecast"));
    EXPECT_EQ(text(list_), "Vermilion\n");
    spell.set_project_words(std::nullopt, nullptr);
    EXPECT_FALSE(spell.in_project());
    EXPECT_TRUE(spell.words()->accepted.accepts("Vermilion"));
    EXPECT_FALSE(spell.words()->accepted.accepts("WeatherAPP"));
}

} // namespace
