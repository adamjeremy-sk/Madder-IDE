// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Spell checking's shared part: the languages, the options of Settings, the accepted words and the
// Add and Ignore All of the right-click menu.

#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/editor_settings.h"
#include "core/result.h"
#include "core/spell_word_list.h"
#include "ui/spell_pool.h"

namespace vermilion::ui {

// What spell checking takes from Settings (core/editor_settings.h).
struct SpellOptions {
    bool check = false;          // the documents that have no choice of their own are checked
    std::string language;        // the language of Settings; empty: the system's
    bool vermilion_words = true; // Vermilion's list (in a project: the project's dictionary)
    bool personal_words = true;  // the personal list Enchant keeps for every program
};

inline bool operator==(const SpellOptions& a, const SpellOptions& b) {
    return a.check == b.check && a.language == b.language &&
           a.vermilion_words == b.vermilion_words && a.personal_words == b.personal_words;
}

inline bool operator!=(const SpellOptions& a, const SpellOptions& b) {
    return !(a == b);
}

// The options of `settings`: check_spelling, spelling_language and the two lists' boxes.
SpellOptions spell_options_of(const EditorSettings& settings);

// The words a check counts as spelt right besides the dictionary's, as one value that is never
// changed once made, so a worker job can read it while the main thread makes the next one.
struct SpellWords {
    // Vermilion's list (or the project's) when its tick box is on, the words added to the
    // personal list in this session when its box is on, and the words of Ignore All.
    WordList accepted;
    // The personal list's tick box: SpellDictionary::knows()'s `personal`.
    bool personal = true;
};

// One per window. Main thread only, but for words() and pool(), whose values worker jobs share.
class SpellChecker {
public:
    // Told on the main loop after a change: `word` now counts as spelt right (its marks can go),
    // or, when it is empty, everything must be checked again (options, lists or languages).
    using Listener = std::function<void(const std::string& word)>;

    // `list_path` is Vermilion's own list (word_list_path()); `locales` the system's language
    // names, most wanted first (g_get_language_names()).
    SpellChecker(std::string list_path, std::vector<std::string> locales);

    SpellChecker(const SpellChecker&) = delete;
    SpellChecker& operator=(const SpellChecker&) = delete;

    // The installed dictionaries (installed_spell_languages()), asked of Enchant on the first call.
    const std::vector<std::string>& languages();

    // The options; a change tells every listener ("" for everything). Vermilion's list is read
    // again when its box is turned on.
    void set_options(const SpellOptions& options);
    const SpellOptions& options() const { return options_; }

    // The dictionary a document checks in (choose_document_language()): `own` (its own choice,
    // from the right-click menu), else the language of Settings, else the system's; "" when none
    // is installed.
    std::string language_for(const std::string& own);

    // The accepted words now; Vermilion's list is read (through RegularFile, within
    // kWordListLimit) on the first call while its box is on. A list that cannot be read counts as
    // empty, and the reason is logged once.
    std::shared_ptr<const SpellWords> words();

    // The dictionaries, for the worker jobs and the menu.
    const std::shared_ptr<SpellPool>& pool() const { return pool_; }

    // The project's dictionary (an IDE built on the editor, inside a project) in place of
    // Vermilion's list: its words, and the function that adds a word to its file
    // (add_to_project_dictionary()). nullopt goes back to Vermilion's list. Tells every listener
    // ("").
    void set_project_words(std::optional<WordList> words,
                           std::function<Status(const std::string&)> add);
    bool in_project() const { return project_words_.has_value(); }

    // Up to five corrections of `word` in the dictionary `language`, best first.
    std::vector<std::string> corrections(const std::string& word, const std::string& language);

    // Add to Vermilion's Dictionary (or to the project's): written to its file, then accepted. On
    // an error nothing is accepted and the error is given.
    Status add_to_vermilion(const std::string& word);

    // Add to Personal Dictionary: Enchant writes it to the personal list of `language`.
    void add_to_personal(const std::string& word, const std::string& language);

    // Ignore All: accepted until the program ends.
    void ignore_all(const std::string& word);

    // Adds a listener; its number takes it out again.
    std::size_t listen(Listener listener);
    void forget(std::size_t number);

    // The most corrections the menu offers.
    static constexpr std::size_t kCorrections = 5;

private:
    void make_words();
    void tell(const std::string& word);

    std::string list_path_;
    std::vector<std::string> locales_;
    std::optional<std::vector<std::string>> languages_; // asked on first use
    SpellOptions options_;
    std::optional<WordList> list_; // Vermilion's list, once read
    bool list_failed_ = false;     // its read failed once (logged)
    std::optional<WordList> project_words_;
    std::function<Status(const std::string&)> project_add_;
    WordList personal_added_; // added to the personal list in this session
    WordList ignored_;        // Ignore All
    std::shared_ptr<const SpellWords> words_;
    std::shared_ptr<SpellPool> pool_ = std::make_shared<SpellPool>();
    std::map<std::size_t, Listener> listeners_;
    std::size_t next_listener_ = 1;
};

} // namespace vermilion::ui
