// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// SpellDictionary over Enchant 2: a broker and a dictionary freed together, and the answers kept.

#include "ui/spell_dictionary.h"

#include <enchant.h>
#include <glib.h>

#include <algorithm>
#include <utility>

namespace vermilion::ui {

namespace {

void add_language(const char* tag, const char* /*provider_name*/, const char* /*provider_desc*/,
                  const char* /*provider_file*/, void* data) {
    static_cast<std::vector<std::string>*>(data)->emplace_back(tag);
}

// Whether Enchant may be asked about `word`: it refuses (with a critical warning) text that is
// empty or not UTF-8.
bool askable(std::string_view word) {
    return !word.empty() && g_utf8_validate(word.data(), static_cast<gssize>(word.size()), nullptr);
}

// Owns an Enchant broker; frees it with the dictionaries it still holds.
struct BrokerFree {
    void operator()(EnchantBroker* broker) const { enchant_broker_free(broker); }
};
using BrokerPtr = std::unique_ptr<EnchantBroker, BrokerFree>;

} // namespace

// The broker and its one dictionary: the dictionary is given back to the broker before the broker
// is freed (Enchant warns of a dictionary that was not).
struct SpellDictionary::Enchant {
    BrokerPtr broker;
    EnchantDict* dict = nullptr; // owned through the broker

    ~Enchant() {
        if (dict != nullptr) {
            enchant_broker_free_dict(broker.get(), dict);
        }
    }
};

std::vector<std::string> installed_spell_languages() {
    std::vector<std::string> tags;
    const BrokerPtr broker(enchant_broker_init());
    if (broker == nullptr) {
        return tags;
    }
    enchant_broker_list_dicts(broker.get(), add_language, &tags);
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
    return tags;
}

std::unique_ptr<SpellDictionary> SpellDictionary::open(const std::string& tag) {
    auto enchant = std::make_unique<Enchant>();
    enchant->broker.reset(enchant_broker_init());
    if (enchant->broker == nullptr || tag.empty()) {
        return nullptr;
    }
    enchant->dict = enchant_broker_request_dict(enchant->broker.get(), tag.c_str());
    if (enchant->dict == nullptr) {
        return nullptr;
    }
    return std::make_unique<SpellDictionary>(std::move(enchant), tag);
}

SpellDictionary::SpellDictionary(std::unique_ptr<Enchant> enchant, std::string tag)
    : enchant_(std::move(enchant)), tag_(std::move(tag)) {}

SpellDictionary::~SpellDictionary() = default;

SpellDictionary::Answer SpellDictionary::ask(std::string_view word) {
    const auto kept = answers_.find(std::string(word));
    if (kept != answers_.end()) {
        return kept->second;
    }
    const auto size = static_cast<ssize_t>(word.size());
    Answer answer;
    const int checked = enchant_dict_check(enchant_->dict, word.data(), size);
    answer.known = checked <= 0; // 0 known, 1 unknown, below 0 an error (never marked)
    answer.personal_only =
        checked == 0 && enchant_dict_is_added(enchant_->dict, word.data(), size) != 0;
    if (answers_.size() >= kKeptAnswers) {
        answers_.clear();
    }
    answers_.emplace(std::string(word), answer);
    return answer;
}

bool SpellDictionary::knows(std::string_view word, bool personal) {
    if (!askable(word)) {
        return true;
    }
    const Answer answer = ask(word);
    return answer.known && (personal || !answer.personal_only);
}

std::vector<std::string> SpellDictionary::corrections(std::string_view word, std::size_t most,
                                                      bool personal) {
    std::vector<std::string> out;
    if (!askable(word) || most == 0) {
        return out;
    }
    std::size_t count = 0;
    char** found = enchant_dict_suggest(enchant_->dict, word.data(),
                                        static_cast<ssize_t>(word.size()), &count);
    for (std::size_t i = 0; i < count && out.size() < most; ++i) {
        const std::string correction = found[i];
        if (personal || !ask(correction).personal_only) {
            out.push_back(correction);
        }
    }
    if (found != nullptr) {
        enchant_dict_free_string_list(enchant_->dict, found);
    }
    return out;
}

void SpellDictionary::add_to_personal(std::string_view word) {
    if (!askable(word)) {
        return;
    }
    enchant_dict_add(enchant_->dict, word.data(), static_cast<ssize_t>(word.size()));
    answers_.erase(std::string(word));
}

} // namespace vermilion::ui
