// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// SpellChecker: the options, the languages, the accepted words and the menu's Add and Ignore All.

#include "ui/spell_checker.h"

#include <utility>

#include "core/log.h"
#include "core/spell_language.h"
#include "ui/spell_dictionary.h"

namespace vermilion::ui {

SpellOptions spell_options_of(const EditorSettings& settings) {
    SpellOptions options;
    options.check = settings.check_spelling;
    options.language = settings.spelling_language;
    options.vermilion_words = settings.spelling_vermilion_words;
    options.personal_words = settings.spelling_personal_words;
    return options;
}

SpellChecker::SpellChecker(std::string list_path, std::vector<std::string> locales)
    : list_path_(std::move(list_path)), locales_(std::move(locales)) {}

const std::vector<std::string>& SpellChecker::languages() {
    if (!languages_.has_value()) {
        languages_ = installed_spell_languages();
    }
    return *languages_;
}

void SpellChecker::set_options(const SpellOptions& options) {
    if (options == options_) {
        return;
    }
    if (options.vermilion_words && !options_.vermilion_words) {
        list_.reset(); // read again: it may have been changed by hand while it was off
        list_failed_ = false;
    }
    options_ = options;
    words_.reset();
    tell(std::string());
}

std::string SpellChecker::language_for(const std::string& own) {
    return choose_document_language(own, options_.language, locales_, languages());
}

std::shared_ptr<const SpellWords> SpellChecker::words() {
    if (words_ == nullptr) {
        make_words();
    }
    return words_;
}

void SpellChecker::make_words() {
    auto made = std::make_shared<SpellWords>();
    made->personal = options_.personal_words;
    if (options_.vermilion_words) {
        if (project_words_.has_value()) {
            made->accepted.merge(*project_words_);
        } else {
            if (!list_.has_value()) {
                Result<WordList> read = read_word_list(list_path_);
                if (!read.is_ok() && !list_failed_) {
                    logging::warning(read.error().message);
                    list_failed_ = true;
                }
                list_ = read.is_ok() ? std::move(read).value() : WordList();
            }
            made->accepted.merge(*list_);
        }
    }
    if (options_.personal_words) {
        made->accepted.merge(personal_added_);
    }
    made->accepted.merge(ignored_);
    words_ = std::move(made);
}

void SpellChecker::set_project_words(std::optional<WordList> words,
                                     std::function<Status(const std::string&)> add) {
    project_words_ = std::move(words);
    project_add_ = project_words_.has_value() ? std::move(add) : nullptr;
    words_.reset();
    tell(std::string());
}

std::vector<std::string> SpellChecker::corrections(const std::string& word,
                                                   const std::string& language) {
    SpellPool::Lease lease = pool_->take(language);
    if (!lease) {
        return {};
    }
    return lease->corrections(word, kCorrections, options_.personal_words);
}

Status SpellChecker::add_to_vermilion(const std::string& word) {
    if (project_words_.has_value()) {
        const Status added = project_add_ ? project_add_(word) : ok_status();
        if (!added.is_ok()) {
            return added;
        }
        project_words_->add(word);
    } else {
        const Status added = add_to_word_list(list_path_, word);
        if (!added.is_ok()) {
            return added;
        }
        if (list_.has_value()) {
            list_->add(word);
        }
    }
    words_.reset();
    tell(word);
    return ok_status();
}

void SpellChecker::add_to_personal(const std::string& word, const std::string& language) {
    SpellPool::Lease lease = pool_->take(language);
    if (lease) {
        lease->add_to_personal(word);
    }
    // The other dictionaries keep the answer they had for the word: the session's list accepts it.
    personal_added_.add(word);
    words_.reset();
    tell(word);
}

void SpellChecker::ignore_all(const std::string& word) {
    ignored_.add(word);
    words_.reset();
    tell(word);
}

std::size_t SpellChecker::listen(Listener listener) {
    const std::size_t number = next_listener_++;
    listeners_.emplace(number, std::move(listener));
    return number;
}

void SpellChecker::forget(std::size_t number) {
    listeners_.erase(number);
}

void SpellChecker::tell(const std::string& word) {
    // A copy: a listener may add or take out listeners.
    const std::map<std::size_t, Listener> now = listeners_;
    for (const auto& entry : now) {
        if (listeners_.count(entry.first) != 0) {
            entry.second(word);
        }
    }
}

} // namespace vermilion::ui
