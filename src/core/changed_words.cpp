// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Compares two lines word by word.

#include "core/changed_words.h"

#include <algorithm>
#include <string>
#include <unordered_map>

namespace vermilion {

namespace {

struct Word {
    std::string_view text;
    std::size_t begin = 0; // in characters
    std::size_t end = 0;
    bool blank = false;
};

enum class Kind { Letters, Blank, Other };

Kind kind_of(char c) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte >= 0x80 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
        (c >= '0' && c <= '9') || c == '_') {
        return Kind::Letters;
    }
    return c == ' ' || c == '\t' ? Kind::Blank : Kind::Other;
}

std::vector<Word> words_of(std::string_view line) {
    std::vector<Word> words;
    std::size_t characters = 0;
    for (std::size_t at = 0; at < line.size();) {
        const Kind kind = kind_of(line[at]);
        Word word;
        word.begin = characters;
        word.blank = kind == Kind::Blank;
        const std::size_t from = at;
        do {
            characters += (static_cast<unsigned char>(line[at]) & 0xC0) == 0x80 ? 0 : 1;
            ++at;
        } while (at < line.size() && kind != Kind::Other && kind_of(line[at]) == kind);
        word.end = characters;
        word.text = line.substr(from, at - from);
        words.push_back(word);
    }
    return words;
}

// The words `kept` says nothing of, joined over blanks that both lines have.
std::vector<WordSpan> spans_of(const std::vector<Word>& words, const std::vector<char>& kept) {
    std::vector<WordSpan> spans;
    std::size_t blanks_from = 0; // the end of the last mark when only blanks came since
    bool only_blanks = false;
    for (std::size_t i = 0; i < words.size(); ++i) {
        if (kept[i] != 0) {
            only_blanks = only_blanks && words[i].blank;
            continue;
        }
        if (only_blanks && spans.back().end == blanks_from) {
            spans.back().end = words[i].end;
        } else {
            spans.push_back(WordSpan{words[i].begin, words[i].end});
        }
        blanks_from = words[i].end;
        only_blanks = true;
    }
    return spans;
}

} // namespace

ChangedWords changed_words(std::string_view left, std::string_view right, MyersWork& work) {
    if (left == right) {
        return ChangedWords{};
    }
    const std::vector<Word> a = words_of(left);
    const std::vector<Word> b = words_of(right);
    std::vector<char> a_kept(a.size(), 0);
    std::vector<char> b_kept(b.size(), 0);
    std::size_t first = 0;
    while (first < a.size() && first < b.size() && a[first].text == b[first].text) {
        a_kept[first] = b_kept[first] = 1;
        ++first;
    }
    std::size_t a_end = a.size();
    std::size_t b_end = b.size();
    while (a_end > first && b_end > first && a[a_end - 1].text == b[b_end - 1].text) {
        a_kept[--a_end] = b_kept[--b_end] = 1;
    }
    if (first < a_end && first < b_end && work.used < work.limit) {
        std::unordered_map<std::string_view, LineNumber> numbers;
        const auto number = [&numbers](const std::vector<Word>& words) {
            std::vector<LineNumber> found;
            found.reserve(words.size());
            for (const Word& word : words) {
                found.push_back(numbers.emplace(word.text, static_cast<LineNumber>(numbers.size()))
                                    .first->second);
            }
            return found;
        };
        const MyersResult result = myers_diff(number(a), LineRange{first, a_end}, number(b),
                                              LineRange{first, b_end}, kMostWordsDiffering, work);
        for (const MatchRun& run : result.runs) {
            for (std::size_t i = 0; i < run.length; ++i) {
                a_kept[run.a_begin + i] = b_kept[run.b_begin + i] = 1;
            }
        }
    }
    std::size_t common = 0;
    std::size_t a_all = 0;
    std::size_t b_all = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const std::size_t length = a[i].blank ? 0 : a[i].end - a[i].begin;
        a_all += length;
        common += a_kept[i] != 0 ? length : 0;
    }
    for (const Word& word : b) {
        b_all += word.blank ? 0 : word.end - word.begin;
    }
    if (common * 3 < std::max(a_all, b_all) || a_all == 0 || b_all == 0) {
        return ChangedWords{};
    }
    return ChangedWords{spans_of(a, a_kept), spans_of(b, b_kept)};
}

} // namespace vermilion
