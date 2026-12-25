// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the words that spell checking looks at, by the rules for code and for prose.

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

#include "core/spell_words.h"

namespace {

using vermilion::spell_words;
using vermilion::SpellRules;
using vermilion::SpellWord;

using Words = std::vector<std::string>;

Words words(std::string_view text, SpellRules rules) {
    Words out;
    for (const SpellWord& word : spell_words(text, rules)) {
        out.emplace_back(text.substr(word.begin, word.end - word.begin));
    }
    return out;
}

Words text_words(std::string_view text) {
    return words(text, SpellRules::Text);
}

Words code_words(std::string_view text) {
    return words(text, SpellRules::Code);
}

// One line of a table: the input and the words each set of rules gives.
struct Case {
    const char* text;
    Words code;
    Words prose;
};

void expect_table(const std::vector<Case>& table) {
    for (const Case& row : table) {
        EXPECT_EQ(code_words(row.text), row.code) << "code: " << row.text;
        EXPECT_EQ(text_words(row.text), row.prose) << "text: " << row.text;
    }
}

TEST(SpellWords, AWordIsARunOfLetters) {
    expect_table({
        {"", {}, {}},
        {"   \t\n", {}, {}},
        {"Hello wrold", {"Hello", "wrold"}, {"Hello", "wrold"}},
        {"one,two;three!", {"one", "two", "three"}, {"one", "two", "three"}},
        {"(quoted)", {"quoted"}, {"quoted"}},
    });
}

TEST(SpellWords, AnApostropheBetweenLettersStaysInside) {
    expect_table({
        {"don't", {"don't"}, {"don't"}},
        {"don\u2019t", {"don\u2019t"}, {"don\u2019t"}},
        {"'quoted'", {"quoted"}, {"quoted"}},
        {"dogs' bones", {"dogs", "bones"}, {"dogs", "bones"}},
        {"rock'n'roll", {"rock'n'roll"}, {"rock'n'roll"}},
        {"a''b", {"a", "b"}, {"a", "b"}},
        {"it' s", {"it", "s"}, {"it", "s"}},
    });
}

TEST(SpellWords, ACombiningMarkBelongsToTheLetterBeforeIt) {
    // café written with e and U+0301.
    EXPECT_EQ(text_words("cafe\u0301 au lait"), (Words{"cafe\u0301", "au", "lait"}));
    EXPECT_EQ(code_words("cafe\u0301 au lait"), (Words{"cafe\u0301", "au", "lait"}));
    // A mark with no letter before it is not a word.
    EXPECT_EQ(text_words("\u0301x"), (Words{"x"}));
}

TEST(SpellWords, OffsetsAreBytesOfUtf8) {
    const std::string text = "na\u00efve \u041f\u0440\u0438\u0432\u0435\u0442";
    const std::vector<SpellWord> found = spell_words(text, SpellRules::Text);
    ASSERT_EQ(found.size(), 2u);
    EXPECT_EQ(found[0], (SpellWord{0, 6}));
    EXPECT_EQ(found[1], (SpellWord{7, 19}));
}

TEST(SpellWords, BytesThatAreNotUtf8SeparateWords) {
    expect_table({
        {"ab\xff"
         "cd ef",
         {"ab", "cd", "ef"},
         {"ab", "cd", "ef"}},
        {"ab\xc3", {"ab"}, {"ab"}},
    });
    EXPECT_EQ(text_words(std::string_view("ab\0cd", 5)), (Words{"ab", "cd"}));
    EXPECT_EQ(code_words(std::string_view("%\0d x", 5)), (Words{"d", "x"}));
}

TEST(SpellWords, EscapesAreSkipped) {
    expect_table({
        {R"(\nWorld)", {"World"}, {"World"}},
        {R"(Tab\there)", {"Tab", "here"}, {"Tab", "here"}},
        {R"(\\new)", {"new"}, {"new"}},
        {R"(\x41bc dog)", {"dog"}, {"dog"}},
        {R"(\u00e9t)", {"t"}, {"t"}},
        {R"(\U0001F600smile)", {"smile"}, {"smile"}},
        {R"(\xyz)", {"yz"}, {"yz"}},
        {R"(end\)", {"end"}, {"end"}},
    });
}

TEST(SpellWords, APieceWithASlashIsAPathOrAUrl) {
    expect_table({
        {"and/or the /usr/lib path", {"the", "path"}, {"the", "path"}},
        {"see https://exmaple.com/pth now", {"see", "now"}, {"see", "now"}},
        {"(https://exmaple.com)", {}, {}},
        {"// This coment", {"This", "coment"}, {"This", "coment"}},
        {"/* blok */", {"blok"}, {"blok"}},
    });
}

TEST(SpellWords, WwwSkipsToTheEndOfItsPiece) {
    expect_table({
        {"www.exmaple.com is", {"is"}, {"is"}},
        {"WWW.Exmaple.org", {}, {}},
        {"Visit:www.exmaple.org now", {"Visit", "now"}, {"Visit", "now"}},
        {"wwwx.exmaple", {}, {"wwwx", "exmaple"}},
        {"www", {"www"}, {"www"}},
    });
}

TEST(SpellWords, AnEmailAddressIsSkipped) {
    expect_table({
        {"mail bob@exmaple.com today", {"mail", "today"}, {"mail", "today"}},
        {"<bob@exmaple.com>", {}, {}},
        {"bob1@2exmaple", {}, {}},
        {"at @ noon", {"at", "noon"}, {"at", "noon"}},
        {"@param name", {"param", "name"}, {"param", "name"}},
        {"foo@ bar", {"foo", "bar"}, {"foo", "bar"}},
        {"(@see", {"see"}, {"see"}},
        {"j\u00f6@exmaple", {}, {}},
    });
}

TEST(SpellWords, CodeSkipsNamesWithUnderscoresDigitsAndInnerCapitals) {
    expect_table({
        {"printf", {"printf"}, {"printf"}},
        {"gtk_widget_show", {}, {"gtk", "widget", "show"}},
        {"_private", {}, {"private"}},
        {"file2", {}, {"file"}},
        {"2nd 3D x2y", {}, {"nd", "D", "x", "y"}},
        {"CamelCase", {}, {"CamelCase"}},
        {"iOS", {}, {"iOS"}},
        {"HTTPServer", {"HTTPServer"}, {"HTTPServer"}},
        {"Hello", {"Hello"}, {"Hello"}},
        {"\u00dcber_alles", {}, {"\u00dcber", "alles"}},
        {"\u00dcn\u00efcode", {"\u00dcn\u00efcode"}, {"\u00dcn\u00efcode"}},
        {"don't_care", {}, {"don't", "care"}},
    });
}

TEST(SpellWords, CodeSkipsWordsInCapitals) {
    expect_table({
        {"NULL and TODO", {"and"}, {"NULL", "and", "TODO"}},
        {"I think", {"think"}, {"I", "think"}},
        {"\u00c9T\u00c9", {}, {"\u00c9T\u00c9"}},
        // Letters without case are neither capitals nor small letters: checked.
        {"\u4e2d\u6587", {"\u4e2d\u6587"}, {"\u4e2d\u6587"}},
    });
}

TEST(SpellWords, CodeSkipsPrintfConversions) {
    expect_table({
        {"%s fiels", {"fiels"}, {"s", "fiels"}},
        {"%-5.2f %1$d %zu %lld %*.*s", {}, {"f", "d", "zu", "lld", "s"}},
        {"%%done", {"done"}, {"done"}},
        {"%sfiles", {"files"}, {"sfiles"}},
        {"50%y", {"y"}, {"y"}},
        {"%", {}, {}},
        {"%5", {}, {}},
        {"%1$", {}, {}},
    });
}

TEST(SpellWords, CodeSkipsBracesWithoutBlanks) {
    expect_table({
        {"{count} itmes", {"itmes"}, {"count", "itmes"}},
        {"${HOME}", {}, {"HOME"}},
        {"{a{b}c}d", {"d"}, {"a", "b", "c", "d"}},
        {"${a b}", {"a", "b"}, {"a", "b"}},
        {"{open", {"open"}, {"open"}},
        {"$dollar", {"dollar"}, {"dollar"}},
        {"{}", {}, {}},
    });
}

TEST(SpellWords, CodeSkipsDottedNames) {
    expect_table({
        {"main.cpp std.io", {}, {"main", "cpp", "std", "io"}},
        {"e.g. end.", {"end"}, {"e", "g", "end"}},
        {"Hello...world", {"Hello", "world"}, {"Hello", "world"}},
        {"v1.2", {}, {"v"}},
        {"end. Next", {"end", "Next"}, {"end", "Next"}},
    });
}

TEST(SpellWords, TheProbeLinesGiveTheWordsAProgrammerExpects) {
    // The lines of the 2026-12-19 probe (spellcheck_design.md), as the comment and string regions.
    EXPECT_EQ(code_words("// This coment has a mispeled word, printf and gtk_widget_show."),
              (Words{"This", "coment", "has", "a", "mispeled", "word", "printf", "and"}));
    EXPECT_EQ(code_words(R"("Hello wrold\nWorld, %s fiels: {count} itmes, don't")"),
              (Words{"Hello", "wrold", "World", "fiels", "itmes", "don't"}));
    EXPECT_EQ(code_words("/* blok comment: snake_case_name, CamelCase, https://exmaple.com/pth */"),
              (Words{"blok", "comment"}));
    EXPECT_EQ(text_words("Plain txt with erors and CamelCase."),
              (Words{"Plain", "txt", "with", "erors", "and", "CamelCase"}));
}

TEST(SpellWords, BlanksIncludeTheNoBreakSpace) {
    EXPECT_EQ(text_words("a/b\u00a0word"), (Words{"word"}));
    EXPECT_EQ(text_words("one\u2003two"), (Words{"one", "two"}));
}

} // namespace
