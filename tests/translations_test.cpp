// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The translations as the program uses them: the language chosen, the forms for a count, and the
// access letters of each menu and window. The tests skip without the German locale that the build
// makes for them (tests/CMakeLists.txt): gettext translates nothing in the locale C.

#include <gtest/gtest.h>

#include <clocale>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/languages.h"
#include "core/path_error.h"
#include "core/translate.h"

namespace vermilion {
namespace {

class TranslationsTest : public ::testing::Test {
protected:
    void SetUp() override {
        setenv("LOCPATH", VERMILION_TEST_LOCALES, 1);
        setenv("LC_ALL", "de_DE.UTF-8", 1);
        unsetenv("LANGUAGE");
        if (std::setlocale(LC_ALL, "") == nullptr) {
            GTEST_SKIP() << "no German locale: the package locales is not installed";
        }
    }

    // The languages of Settings but English.
    static std::vector<std::string> translated() {
        std::vector<std::string> ids;
        for (const Language& language : kLanguages) {
            if (std::string(language.id) != "en") {
                ids.emplace_back(language.id);
            }
        }
        return ids;
    }

    static void start(const std::string& language) {
        start_translations(VERMILION_TEST_TRANSLATIONS, language);
    }

    static std::string lines(std::uint64_t count) {
        return tr_count("{count} unchanged line", "{count} unchanged lines", count);
    }
};

TEST_F(TranslationsTest, EveryLanguageOfSettingsIsThere) {
    std::set<std::string> seen = {"_Save"};
    for (const std::string& id : translated()) {
        start(id);
        EXPECT_TRUE(seen.insert(tr("_Save")).second) << id << ": " << tr("_Save");
    }
}

TEST_F(TranslationsTest, TheChoiceOfSettingsComesBeforeTheSystemsLanguage) {
    start("");
    EXPECT_STREQ(tr("_Save"), "_Speichern");
    start("ru");
    EXPECT_STREQ(tr("_Save"), "_Сохранить");
    start("en");
    EXPECT_STREQ(tr("_Save"), "_Save");
}

TEST_F(TranslationsTest, ATextNobodyHasTranslatedIsEnglish) {
    start("de");
    EXPECT_STREQ(tr("A text of a newer Vermilion"), "A text of a newer Vermilion");
    EXPECT_STREQ(tr_in("nowhere", "_Save"), "_Save");
    EXPECT_STREQ(tr_count("one thing", "many things", 1), "one thing");
    EXPECT_STREQ(tr_count("one thing", "many things", 2), "many things");
}

TEST_F(TranslationsTest, AWordOfAGivenPlaceHasItsOwnTranslation) {
    start("de");
    EXPECT_STREQ(tr_in("typed answer", "yes"), "ja");
    EXPECT_STREQ(tr_in("thousands separator", ","), ".");
}

TEST_F(TranslationsTest, ACountHasTheFormsOfTheLanguage) {
    start("ru"); // one form for 1 and 21, one for 2 to 4 and 22, one for the others
    EXPECT_EQ(lines(1), lines(21));
    EXPECT_EQ(lines(2), lines(24));
    EXPECT_EQ(lines(5), lines(11));
    EXPECT_EQ(lines(5), lines(0));
    EXPECT_NE(lines(1), lines(2));
    EXPECT_NE(lines(2), lines(5));
    EXPECT_NE(lines(1), lines(5));
    start("id");
    EXPECT_EQ(lines(1), lines(2));
    start("fr");
    EXPECT_EQ(lines(0), lines(1));
    EXPECT_NE(lines(1), lines(2));
    start("de");
    EXPECT_NE(lines(0), lines(1));
    EXPECT_EQ(lines(0), lines(2));
}

// A form that also stands for 21 must show the number.
TEST_F(TranslationsTest, EveryFormShowsTheCount) {
    for (const std::string& id : translated()) {
        start(id);
        for (std::uint64_t count : {0, 1, 2, 5, 21}) {
            EXPECT_NE(lines(count).find("{count}"), std::string::npos) << id << ' ' << count;
        }
    }
}

// The save and the messages take the reason out of a message again, whatever the order of words.
TEST_F(TranslationsTest, TheReasonComesOutOfAnErrorInEveryLanguage) {
    for (const std::string& id : translated()) {
        start(id);
        for (const std::string path : {"/a/b.txt", "/a: b/{reason}", "/„a“"}) {
            const std::string read = read_error(path, "x: y").message;
            const std::string write = write_error(path, "x: y").message;
            EXPECT_NE(read, "Could not read " + path + ": x: y") << id;
            EXPECT_NE(read, write) << id;
            EXPECT_EQ(path_error_reason(path, read), "x: y") << read;
            EXPECT_EQ(path_error_reason(path, write), "x: y") << write;
        }
    }
}

// The labels of one menu or one window, by their English texts.
const std::vector<std::vector<const char*>>& neighbours() {
    static const std::vector<std::vector<const char*>> all = {
        {"_File", "_Edit", "_Search", "_View", "_Tools", "_Help"},
        {"_New File", "_Open…", "_Save", "Save _As…", "_Reload from Disk", "Print Pre_view",
         "_Print…", "_Close Tab", "_Quit"},
        {"_Undo", "_Redo", "Cu_t", "_Copy", "_Paste", "Select _All", "_Move Line Up",
         "Move Line _Down", "Insert Page _Break"},
        {"_Find…", "_Replace…", "_Go to Line…"},
        {"_Word Wrap", "Zoom _In", "Zoom _Out", "Normal _Size", "_Next Tab", "_Previous Tab"},
        {"Compare with _Disk", "Compare with Clip_board", "_Rearview Diff", "_Check Spelling",
         "_Next Misspelt Word", "_Previous Misspelt Word", "_Settings…"},
        {"_Index", "_About"},
        {"_Find what:", "Find _Next", "Find _Previous", "Cl_ose", "Match _case",
         "Match _whole word only", "Regular e_xpression"},
        {"_Find what:", "Re_place with:", "Find _Next", "Find Pre_vious", "_Replace",
         "Replace _All", "Cl_ose", "Match _case", "Match _whole word only", "Regular e_xpression",
         "Whole _document", "_Selection only"},
        {"_Find what:", "Re_place with:", "Find _Next", "Find Pre_vious", "_Replace", "C_ancel",
         "Cl_ose", "Match _case", "Match _whole word only", "Regular e_xpression",
         "Whole _document", "_Selection only"},
        {"_Line or line:column:", "_Go", "_Cancel"},
        {"_Colours", "_Line numbers", "_Header with the name and the page", "_Previous", "_Next",
         "Zoom _Out", "Zoom _In", "_Whole Page", "P_rint…", "Clo_se"},
        {"_OK", "_Cancel", "_Apply", "_Theme:", "_Language:", "_Highlight current line",
         "Use _system font", "Start ma_ximized", "Use c_urrent size"},
        {"_OK", "_Cancel", "_Apply", "_Tab width:", "Indent _with:", "Auto-_indent",
         "_Matching brackets", "T_ypewriter mode", "Centre on a clic_k", "Check _spelling",
         "_Language:", "_{program}'s word list", "_Personal word list"},
        {"_OK", "_Cancel", "_Apply", "On _start:", "Long _line limit:", "Large _file limit:",
         "Ask before _reloading files over 10 MB"},
        {"Use _Left", "Use _Both", "_Keep Mine"}};
    return all;
}

// The access letter of a label (the program's name filled in) in lower case, as one character of
// UTF-8, or empty without one.
std::string letter_of(const std::string& text) {
    const std::string label = vermilion::fill(text, {{"program", "Vermilion"}});
    const std::size_t mark = label.find('_');
    if (mark == std::string::npos || mark + 1 >= label.size()) {
        return std::string();
    }
    const unsigned char first = static_cast<unsigned char>(label[mark + 1]);
    std::string letter = label.substr(mark + 1, first >= 0xc0 ? 2 : 1);
    if (first < 0x80) {
        letter[0] = static_cast<char>(first >= 'A' && first <= 'Z' ? first + 32 : first);
    } else if (first == 0xd0 && static_cast<unsigned char>(letter[1]) <= 0x9f) { // А to П
        letter[1] = static_cast<char>(letter[1] + 0x20);
    } else if (first == 0xd0 && static_cast<unsigned char>(letter[1]) <= 0xaf) { // Р to Я
        letter = std::string("\xd1") + static_cast<char>(letter[1] - 0x20);
    }
    return letter;
}

TEST_F(TranslationsTest, NoTwoLabelsOfAMenuOrAWindowShareTheirAccessLetter) {
    EXPECT_EQ(letter_of("_Файл"), letter_of("на _ф"));
    EXPECT_EQ(letter_of("_Правка"), "п");
    EXPECT_EQ(letter_of("Save _As…"), "a");
    std::vector<std::string> ids = translated();
    ids.emplace_back("en");
    for (const std::string& id : ids) {
        start(id);
        for (const std::vector<const char*>& group : neighbours()) {
            std::map<std::string, std::string> taken;
            for (const char* english : group) {
                const std::string label = tr(english);
                const std::string letter = letter_of(label);
                EXPECT_FALSE(letter.empty()) << id << ": " << label;
                EXPECT_TRUE(taken.emplace(letter, label).second)
                    << id << ": " << label << " and " << taken[letter];
                if (id != "en" && std::string(english) != "_OK") {
                    EXPECT_NE(label, english) << "no such text, or not translated to " << id;
                }
            }
        }
    }
}

} // namespace
} // namespace vermilion
