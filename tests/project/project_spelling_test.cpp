// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for a project's spelling parts: the language in project.xml and the project's dictionary.

#include <gtest/gtest.h>
#include <sys/stat.h>

#include <string>
#include <utility>
#include <vector>

#include "core/spell_word_list.h"
#include "project/project_dictionary.h"
#include "project/project_file.h"
#include "project/project_folder.h"
#include "project/result.h"
#include "project/user_store.h"
#include "project_test_util.h"

namespace {

using madder::add_to_project_dictionary;
using madder::ProjectFile;
using madder::ProjectFolder;
using madder::read_project_dictionary;
using madder::Result;
using vermilion::kWordListLimit;
using vermilion::WordList;

using Words = std::vector<std::string>;

const std::string kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

Result<ProjectFile> parse(const std::string& text) {
    return madder::parse_project_file(text, "p.xml");
}

std::string with_language(const std::string& language) {
    return "<project format=\"1\"><name>A</name>" + language + "</project>";
}

TEST(ProjectSpellingLanguage, IsReadWhenTheFileNamesOne) {
    const Result<ProjectFile> got =
        parse(with_language("<spelling-language>en_GB</spelling-language>"));
    ASSERT_TRUE(got.is_ok());
    EXPECT_EQ(got.value().spelling_language, "en_GB");
    const Result<ProjectFile> none = parse(with_language(""));
    ASSERT_TRUE(none.is_ok());
    EXPECT_EQ(none.value().spelling_language, "");
}

TEST(ProjectSpellingLanguage, OnlyALanguageTagIsRead) {
    for (const std::string bad : {"", "e", "1en", "en-GB", "en GB", "../x", "fr_FR.UTF-8"}) {
        const Result<ProjectFile> got =
            parse(with_language("<spelling-language>" + bad + "</spelling-language>"));
        ASSERT_FALSE(got.is_ok()) << bad;
        EXPECT_EQ(got.error().message,
                  "Could not read p.xml: line 1, column 35: value of <spelling-language> not a "
                  "language tag")
            << bad;
    }
}

TEST(ProjectSpellingLanguage, TheListHoldsOneOfAtMost32Characters) {
    const std::string longest(32, 'a');
    EXPECT_TRUE(
        parse(with_language("<spelling-language>" + longest + "</spelling-language>")).is_ok());
    const Result<ProjectFile> too_long =
        parse(with_language("<spelling-language>" + longest + "a</spelling-language>"));
    ASSERT_FALSE(too_long.is_ok());
    EXPECT_NE(too_long.error().message.find("value of <spelling-language> too long (over 32 "
                                            "characters)"),
              std::string::npos);
    const Result<ProjectFile> two = parse(with_language(
        "<spelling-language>en</spelling-language><spelling-language>fr</spelling-language>"));
    ASSERT_FALSE(two.is_ok());
    EXPECT_NE(two.error().message.find("too many <spelling-language>"), std::string::npos);
}

TEST(ProjectSpellingLanguage, ANewFileHoldsItOnlyWhenGiven) {
    const Result<std::string> plain = madder::project_file_text("WeatherAPP");
    ASSERT_TRUE(plain.is_ok());
    EXPECT_EQ(plain.value(),
              kHead + "<project format=\"1\">\n  <name>WeatherAPP</name>\n</project>\n");
    const Result<std::string> with = madder::project_file_text("WeatherAPP", "en_GB");
    ASSERT_TRUE(with.is_ok());
    EXPECT_EQ(with.value(), kHead + "<project format=\"1\">\n  <name>WeatherAPP</name>\n"
                                    "  <spelling-language>en_GB</spelling-language>\n</project>\n");
    const Result<ProjectFile> back = parse(with.value());
    ASSERT_TRUE(back.is_ok());
    EXPECT_EQ(back.value().spelling_language, "en_GB");
    const Result<std::string> bad = madder::project_file_text("WeatherAPP", "en-GB");
    ASSERT_FALSE(bad.is_ok());
    EXPECT_EQ(bad.error().message, "not a language tag");
}

TEST(ProjectSpellingLanguage, TheIgnoreFileLetsTheDictionaryIntoGit) {
    const std::string text = madder::kIgnoreFileText;
    EXPECT_NE(text.find("\n!/dictionary.txt\n"), std::string::npos);
    EXPECT_EQ(std::string(madder::kDictionaryName), "dictionary.txt");
}

class ProjectDictionaryTest : public project_test::FolderTest {
protected:
    // The .madder folder of the project p, made with the project when missing.
    ProjectFolder folder() const {
        make_folder("p");
        Result<ProjectFolder> got = ProjectFolder::create(at("p"));
        EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
        return std::move(got).value();
    }

    std::string path() const { return at("p/.madder/dictionary.txt"); }
};

TEST_F(ProjectDictionaryTest, NoFileIsAnEmptyList) {
    const Result<vermilion::WordList> list = read_project_dictionary(folder());
    ASSERT_TRUE(list.is_ok());
    EXPECT_TRUE(list.value().empty());
}

TEST_F(ProjectDictionaryTest, TheFileIsReadAsAWordList) {
    make_file("p/.madder/dictionary.txt", "Vermilion\r\nGtkSourceView\n\nbad\xff\n");
    const Result<vermilion::WordList> list = read_project_dictionary(folder());
    ASSERT_TRUE(list.is_ok());
    EXPECT_EQ(list.value().words(), (Words{"GtkSourceView", "Vermilion"}));
}

TEST_F(ProjectDictionaryTest, ALinkOrAListOverTheLimitIsRefused) {
    make_file("elsewhere.txt", "secret\n");
    make_link("p/.madder/dictionary.txt", at("elsewhere.txt"));
    const Result<vermilion::WordList> link = read_project_dictionary(folder());
    ASSERT_FALSE(link.is_ok());
    EXPECT_EQ(link.error().message, "Could not read " + path() + ": link not allowed");
    const auto refused = add_to_project_dictionary(folder(), "word");
    ASSERT_FALSE(refused.is_ok());
    EXPECT_EQ(refused.error().message, "Could not add word to " + path() + ": link not allowed");
    EXPECT_EQ(text_of("elsewhere.txt"), "secret\n");
    std::filesystem::remove(path());
    make_file("p/.madder/dictionary.txt", std::string(vermilion::kWordListLimit + 1, 'a'));
    const Result<vermilion::WordList> large = read_project_dictionary(folder());
    ASSERT_FALSE(large.is_ok());
    EXPECT_EQ(large.error().message.rfind("Could not read " + path() + ": file too large", 0), 0u);
}

TEST_F(ProjectDictionaryTest, AddWritesASharedSortedList) {
    const ProjectFolder project = folder();
    const mode_t before = ::umask(022);
    const auto first = add_to_project_dictionary(project, "Vermilion");
    const auto second = add_to_project_dictionary(project, "Enchant");
    ::umask(before);
    ASSERT_TRUE(first.is_ok());
    ASSERT_TRUE(second.is_ok());
    EXPECT_EQ(text_of("p/.madder/dictionary.txt"), "Enchant\nVermilion\n");
    EXPECT_EQ(mode_of("p/.madder/dictionary.txt"), 0644u);
}

TEST_F(ProjectDictionaryTest, AddKeepsATeammatesWordsAndWritesNothingForAHeldWord) {
    make_file("p/.madder/dictionary.txt", "zebra\nmango\n");
    ASSERT_TRUE(add_to_project_dictionary(folder(), "mango").is_ok());
    EXPECT_EQ(text_of("p/.madder/dictionary.txt"), "zebra\nmango\n");
    ASSERT_TRUE(add_to_project_dictionary(folder(), "apple").is_ok());
    EXPECT_EQ(text_of("p/.madder/dictionary.txt"), "apple\nmango\nzebra\n");
}

TEST_F(ProjectDictionaryTest, ANonWordOrAListThatWouldPassTheLimitIsRefused) {
    const auto word = add_to_project_dictionary(folder(), "two words");
    ASSERT_FALSE(word.is_ok());
    EXPECT_EQ(word.error().message, "Could not add two words to " + path() + ": not a word");
    std::string full;
    char line[16];
    for (int n = 0; full.size() + 11 <= vermilion::kWordListLimit; ++n) {
        g_snprintf(line, sizeof line, "w%09d\n", n);
        full += line;
    }
    make_file("p/.madder/dictionary.txt", full);
    const auto large = add_to_project_dictionary(folder(), "toolong");
    ASSERT_FALSE(large.is_ok());
    EXPECT_EQ(large.error().message,
              "Could not add toolong to " + path() + ": the word list is larger than 1 MB");
    EXPECT_EQ(text_of("p/.madder/dictionary.txt"), full);
}

} // namespace
