// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A list of words that spell checking accepts: its text, its file, and a word added to it.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "core/translate.h"

namespace vermilion {

// The most bytes a word list file may hold, Vermilion's words.txt and a project's dictionary.txt
// alike (LB-28's way: a list is read whole, so a larger file is refused instead).
inline constexpr std::uint64_t kWordListLimit = 1024 * 1024;

// The most bytes of one word in a list.
inline constexpr std::size_t kListWordLength = 100;

// The name of Vermilion's own list in its settings folder (a name never changes).
inline constexpr const char* kWordListFileName = "words.txt";

// REASON in the errors of read_word_list() and add_to_word_list() for a file over kWordListLimit.
inline constexpr const char* kWordListTooLarge = tr_later("the word list is larger than 1 MB");

// Whether `word` can be held in a list: UTF-8, 1 to kListWordLength bytes, with no blank (white
// space of Unicode) and no control character.
bool is_list_word(std::string_view word);

// The words of a list, sorted by their bytes, each once. A word is accepted as its list holds it;
// one in capitals also when the list holds it in small letters or with only its first letter a
// capital, and one with only its first letter a capital also when the list holds it in small
// letters (as Enchant's personal list does: "hello" accepts Hello and HELLO, "Hello" accepts
// HELLO, but never the other way round).
class WordList {
public:
    WordList() = default;

    // The list in `text`: one word per line, a line feed or a carriage return and line feed between
    // them. A byte-order mark at the start and blanks around a word are left out; an empty line and
    // a line that is not is_list_word() (bytes that are not UTF-8 among them) are dropped.
    static WordList parse(std::string_view text);

    // Whether the list holds exactly `word`.
    bool contains(std::string_view word) const;

    // Whether `word` counts as spelt right by the rules above.
    bool accepts(std::string_view word) const;

    // Adds `word` in its place; false, and nothing changes, when it is there already or is not
    // is_list_word().
    bool add(std::string_view word);

    // Adds every word of `other`.
    void merge(const WordList& other);

    const std::vector<std::string>& words() const { return words_; }
    bool empty() const { return words_.empty(); }

    // The text of the list's file: each word followed by a line feed.
    std::string text() const;

private:
    std::vector<std::string> words_;
};

// The path of Vermilion's own list: $XDG_CONFIG_HOME/vermilion/words.txt.
std::string word_list_path();

// Reads the list at `path` through RegularFile, a link followed. No file: an empty list. Every
// error reads "Could not read PATH: REASON": RegularFile's reasons (a FIFO, a device or a folder
// is refused) and kWordListTooLarge.
Result<WordList> read_word_list(const std::string& path);

// "Could not add WORD to PATH: REASON".
Error word_not_added(const std::string& path, std::string_view word, const std::string& reason);

// Adds `word` to the list at `path`: the file is read again (another program may have added to
// it), the word put in its place, and the whole list written through a temporary file renamed over
// it (rewrite_file: a link stays and leads to the file written, the mode is kept), the folder made
// when it is missing. Nothing is written when the list holds the word already. Every error reads
// "Could not add WORD to PATH: REASON", and nothing is written then: "not a word" when `word` is
// not is_list_word(), the reason of read_word_list() when the file cannot be read, and
// kWordListTooLarge when the list would grow past kWordListLimit.
Status add_to_word_list(const std::string& path, std::string_view word);

} // namespace vermilion
