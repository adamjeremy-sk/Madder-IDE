// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// misspelt_in(): regions in characters turned into bytes, their words asked, the answers turned
// back.

#include "core/spell_piece.h"

namespace vermilion {

namespace {

constexpr std::size_t kWordsBetweenStops = 256;

// Walks a UTF-8 text forward only, keeping the byte and the character it is at.
class Cursor {
public:
    explicit Cursor(std::string_view text) : text_(text) {}

    // Moves to the character `target` (never back); the end of the text when it is past it.
    void to_char(std::size_t target) {
        while (char_ < target && byte_ < text_.size()) {
            ++byte_;
            while (byte_ < text_.size() && is_continuation(text_[byte_])) {
                ++byte_;
            }
            ++char_;
        }
    }

    // Moves to the byte `target` (never back; the start of a character), counting the characters
    // on the way by their first bytes.
    void to_byte(std::size_t target) {
        while (byte_ < target && byte_ < text_.size()) {
            if (!is_continuation(text_[byte_])) {
                ++char_;
            }
            ++byte_;
        }
    }

    std::size_t byte() const { return byte_; }
    std::size_t character() const { return char_; }

private:
    static bool is_continuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

    std::string_view text_;
    std::size_t byte_ = 0;
    std::size_t char_ = 0;
};

} // namespace

std::vector<CharRange> misspelt_in(std::string_view text, const std::vector<CharRange>& regions,
                                   SpellRules rules,
                                   const std::function<bool(std::string_view)>& known,
                                   const std::function<bool()>& stop) {
    std::vector<CharRange> found;
    Cursor cursor(text);
    std::size_t asked = 0;
    for (const CharRange& region : regions) {
        if (stop()) {
            return found;
        }
        cursor.to_char(region.begin);
        const std::size_t region_byte = cursor.byte();
        Cursor end = cursor;
        end.to_char(region.end);
        const std::string_view part = text.substr(region_byte, end.byte() - region_byte);
        for (const SpellWord& word : spell_words(part, rules)) {
            const std::string_view spelt = part.substr(word.begin, word.end - word.begin);
            if (!known(spelt)) {
                cursor.to_byte(region_byte + word.begin);
                const std::size_t begin = cursor.character();
                cursor.to_byte(region_byte + word.end);
                found.push_back(CharRange{begin, cursor.character()});
            }
            if (++asked % kWordsBetweenStops == 0 && stop()) {
                return found;
            }
        }
        cursor = end;
    }
    return found;
}

} // namespace vermilion
