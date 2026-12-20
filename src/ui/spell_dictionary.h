// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One Enchant 2 dictionary: the words it knows, its corrections, and the personal list it adds to.

#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace vermilion::ui {

// The tags of the dictionaries Enchant finds (every provider's, each once), sorted. Asks a broker
// of its own, so any thread may call it.
std::vector<std::string> installed_spell_languages();

// One dictionary of one language with the broker that made it. Enchant is not thread-safe: a
// dictionary is used by one thread at a time (SpellPool hands each one to one job), never by two
// at once. Every Enchant dictionary also reads the person's personal list,
// ~/.config/enchant/<tag>.dic, which Enchant 2.3 (Ubuntu 24.04) has no way to leave out
// (enchant_broker_request_dict_with_pwl came later), and which a request makes, empty, when it is
// missing: so check() leaves the personal list out by asking Enchant whether a word it knows is in
// that list (enchant_dict_is_added), and counts such a word as unknown when the personal list is
// off. Not copyable.
class SpellDictionary {
public:
    // The dictionary of `tag` (an installed one: see installed_spell_languages()); nullptr when
    // Enchant has none for it. Takes tens of milliseconds (the dictionary is loaded): call it on a
    // worker thread when it can be.
    static std::unique_ptr<SpellDictionary> open(const std::string& tag);

    struct Enchant; // the broker and the dictionary, freed together

    // Use open(); the Enchant parts are open()'s own.
    SpellDictionary(std::unique_ptr<Enchant> enchant, std::string tag);
    ~SpellDictionary();

    SpellDictionary(const SpellDictionary&) = delete;
    SpellDictionary& operator=(const SpellDictionary&) = delete;

    const std::string& tag() const { return tag_; }

    // Whether the dictionary knows `word` (UTF-8, not empty; anything else is "known", so it is
    // never marked); with `personal` false, a word that only the personal list holds is unknown.
    // Enchant's answers are kept (up to kKeptAnswers words, then forgotten all at once).
    bool knows(std::string_view word, bool personal);

    // Up to `most` corrections of `word`, Enchant's best first; without `personal`, none that only
    // the personal list holds.
    std::vector<std::string> corrections(std::string_view word, std::size_t most, bool personal);

    // Adds `word` to the personal list (Enchant writes ~/.config/enchant/<tag>.dic, which other
    // programs read too).
    void add_to_personal(std::string_view word);

    // How many answers are kept now (for the tests), and the most knows() keeps.
    std::size_t kept() const { return answers_.size(); }
    static constexpr std::size_t kKeptAnswers = 100000;

private:
    // What Enchant answered for a word: known, and held by the personal list (Enchant answers
    // "known" for it whether or not the dictionary itself has it).
    struct Answer {
        bool known = false;
        bool personal_only = false;
    };

    Answer ask(std::string_view word);

    std::unique_ptr<Enchant> enchant_;
    std::string tag_;
    std::unordered_map<std::string, Answer> answers_;
};

} // namespace vermilion::ui
