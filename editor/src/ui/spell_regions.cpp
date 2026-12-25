// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The rules of a buffer's language and its regions without the no-spell-check context class.

#include "ui/spell_regions.h"

namespace vermilion::ui {

namespace {

// Whether `language` is in the section of the one with this id. GtkSourceView gives a section's
// name in the language of the system, so two names from it are compared and none with a word here.
bool same_section(GtkSourceLanguage* language, const char* id) {
    GtkSourceLanguage* other = gtk_source_language_manager_get_language(
        gtk_source_language_manager_get_default(), id); // borrowed; may be null
    if (other == nullptr) {
        return false;
    }
    return g_strcmp0(gtk_source_language_get_section(language),
                     gtk_source_language_get_section(other)) == 0;
}

} // namespace

SpellRules spell_rules_of(GtkSourceBuffer* buffer) {
    GtkSourceLanguage* language = gtk_source_buffer_get_language(buffer); // borrowed; may be null
    if (language == nullptr) {
        return SpellRules::Text;
    }
    return same_section(language, "c") || same_section(language, "sh") ? SpellRules::Code
                                                                       : SpellRules::Text;
}

bool has_context_classes(GtkSourceBuffer* buffer) {
    return gtk_source_buffer_get_language(buffer) != nullptr &&
           gtk_source_buffer_get_highlight_syntax(buffer) != FALSE;
}

std::vector<CharRange> checked_regions(GtkSourceBuffer* buffer, const GtkTextIter& start,
                                       const GtkTextIter& end) {
    std::vector<CharRange> regions;
    const int first = gtk_text_iter_get_offset(&start);
    const int last = gtk_text_iter_get_offset(&end);
    if (last <= first) {
        return regions;
    }
    if (!has_context_classes(buffer)) {
        regions.push_back(CharRange{0, static_cast<std::size_t>(last - first)});
        return regions;
    }
    GtkTextIter at = start;
    bool skipped = gtk_source_buffer_iter_has_context_class(buffer, &at, kNoSpellCheckClass);
    while (gtk_text_iter_get_offset(&at) < last) {
        GtkTextIter next = at;
        if (!gtk_source_buffer_iter_forward_to_context_class_toggle(buffer, &next,
                                                                    kNoSpellCheckClass) ||
            gtk_text_iter_compare(&next, &end) > 0) {
            next = end;
        }
        if (!skipped && gtk_text_iter_compare(&at, &next) < 0) {
            regions.push_back(
                CharRange{static_cast<std::size_t>(gtk_text_iter_get_offset(&at) - first),
                          static_cast<std::size_t>(gtk_text_iter_get_offset(&next) - first)});
        }
        if (gtk_text_iter_equal(&next, &end)) {
            break;
        }
        at = next;
        skipped = gtk_source_buffer_iter_has_context_class(buffer, &at, kNoSpellCheckClass);
    }
    return regions;
}

} // namespace vermilion::ui
