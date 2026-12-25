// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// spell_words(): a text cut into pieces at blanks, and each piece into the words to check.

#include "core/spell_words.h"

#include "core/spell_chars.h"
#include "core/spell_skips.h"

namespace vermilion {

namespace {

using spell::Char;
using spell::char_at;
using spell::is_apostrophe;
using spell::is_capital;
using spell::is_digit;
using spell::is_letter;
using spell::is_mark;
using spell::is_small;
using spell::kNotText;

class Splitter {
public:
    Splitter(std::string_view text, SpellRules rules)
        : text_(text), code_(rules == SpellRules::Code) {}

    std::vector<SpellWord> run() {
        std::size_t at = 0;
        while (at < text_.size()) {
            const Char ch = char_at(text_, at);
            if (spell::is_blank(ch.c)) {
                at += ch.size;
                continue;
            }
            const std::size_t end = piece_end(at);
            if (!spell::is_path(text_, at, end) && !spell::is_address(text_, at, end)) {
                split_piece(at, end);
            }
            at = end;
        }
        return std::move(words_);
    }

private:
    std::size_t piece_end(std::size_t at) const {
        while (at < text_.size()) {
            const Char ch = char_at(text_, at);
            if (spell::is_blank(ch.c)) {
                break;
            }
            at += ch.size;
        }
        return at;
    }

    void split_piece(std::size_t at, std::size_t end) {
        while (at < end) {
            const Char ch = char_at(text_, at);
            if (ch.c == '\\') {
                at = spell::skip_escape(text_, at, end);
            } else if (code_ && ch.c == '%') {
                at = spell::skip_conversion(text_, at, end);
            } else if (code_ && (ch.c == '{' || ch.c == '$')) {
                at = spell::skip_braces(text_, at, end);
            } else if (is_letter(ch.c) || (code_ && (is_digit(ch.c) || ch.c == '_'))) {
                if (spell::starts_www(text_, at, end)) {
                    return;
                }
                at = code_ ? take_name(at, end) : take_word(at, end);
            } else {
                at += ch.size;
            }
        }
    }

    // Whether an apostrophe at `at` has a letter right after it (the caller knows the one before).
    bool apostrophe_inside(std::size_t at, std::size_t end, const Char& ch) const {
        if (!is_apostrophe(ch.c) || at + ch.size >= end) {
            return false;
        }
        return is_letter(char_at(text_, at + ch.size).c);
    }

    // Text rules: letters, marks after them, and apostrophes between letters.
    std::size_t take_word(std::size_t begin, std::size_t end) {
        std::size_t at = begin;
        gunichar last = kNotText;
        while (at < end) {
            const Char ch = char_at(text_, at);
            const bool letter = is_letter(ch.c);
            if (letter || (at > begin && is_mark(ch.c)) ||
                (is_letter(last) && apostrophe_inside(at, end, ch))) {
                if (letter) {
                    last = ch.c;
                } else if (is_apostrophe(ch.c)) {
                    last = kNotText;
                }
                at += ch.size;
                continue;
            }
            break;
        }
        words_.push_back(SpellWord{begin, at});
        return at;
    }

    // Code rules: a whole name, skipped when it holds an underscore, a digit, a dot or a capital
    // after a small letter, or has capitals and no small letter.
    std::size_t take_name(std::size_t begin, std::size_t end) {
        std::size_t at = begin;
        gunichar last = kNotText; // the last letter, digit or underscore
        bool skip = false;
        bool small = false;
        bool capital = false;
        while (at < end) {
            const Char ch = char_at(text_, at);
            if (is_letter(ch.c)) {
                skip = skip || (is_capital(ch.c) && is_small(last));
                small = small || is_small(ch.c);
                capital = capital || is_capital(ch.c);
                last = ch.c;
            } else if (is_digit(ch.c) || ch.c == '_') {
                skip = true;
                last = ch.c;
            } else if (at > begin && is_mark(ch.c)) {
                // part of the letter before it
            } else if (is_letter(last) && apostrophe_inside(at, end, ch)) {
                last = kNotText;
            } else if (ch.c == '.' && last != kNotText && at + 1 < end && continues_name(at + 1)) {
                skip = true;
                last = kNotText;
            } else {
                break;
            }
            at += ch.size;
        }
        if (!skip && (small || !capital)) { // letters without case have neither
            words_.push_back(SpellWord{begin, at});
        }
        return at;
    }

    bool continues_name(std::size_t at) const {
        const gunichar c = char_at(text_, at).c;
        return is_letter(c) || is_digit(c) || c == '_';
    }

    std::string_view text_;
    bool code_;
    std::vector<SpellWord> words_;
};

} // namespace

std::vector<SpellWord> spell_words(std::string_view text, SpellRules rules) {
    return Splitter(text, rules).run();
}

} // namespace vermilion
