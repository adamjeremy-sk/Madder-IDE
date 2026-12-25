// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The four functions over gettext, and the names in braces.

#include "core/translate.h"

#include <libintl.h>

#include <clocale>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>

#include "core/editor_program.h"

namespace vermilion {

namespace {

// Between the context and the text in a catalogue, as gettext's own pgettext() has it.
constexpr char kContextEnd = '\004';

bool g_started = false;

// The catalogue: the running program's folder names it.
const char* domain() {
    return program().folder.c_str();
}

} // namespace

const char* tr(const char* text) {
    return g_started ? dgettext(domain(), text) : text;
}

const char* tr_count(const char* one, const char* many, std::uint64_t count) {
    if (!g_started) {
        return count == 1 ? one : many;
    }
    return dngettext(domain(), one, many, static_cast<unsigned long>(count));
}

const char* tr_in(const char* where, const char* text) {
    if (!g_started) {
        return text;
    }
    const std::string key = std::string(where) + kContextEnd + text;
    const char* found = dgettext(domain(), key.c_str());
    return found == key.c_str() ? text : found; // gettext gives the key itself back for nothing
}

bool translated() {
    return g_started &&
           *dgettext(domain(), "") != '\0'; // the empty text gives a catalogue's header
}

std::string fill(const std::string& text, std::initializer_list<Filling> fillings) {
    std::string result;
    std::size_t at = 0;
    while (at < text.size()) {
        const std::size_t open = text.find('{', at);
        const std::size_t close = open == std::string::npos ? open : text.find('}', open);
        if (close == std::string::npos) {
            break;
        }
        const std::string name = text.substr(open + 1, close - open - 1);
        const Filling* found = nullptr;
        for (const Filling& filling : fillings) {
            if (name == filling.name) {
                found = &filling;
            }
        }
        result.append(text, at, open - at);
        if (found != nullptr) {
            result += found->value;
            at = close + 1;
        } else {
            result += '{';
            at = open + 1;
        }
    }
    return result.append(text, at, std::string::npos);
}

void start_translations(const std::string& folder, const std::string& language) {
    if (!language.empty()) {
        setenv("LANGUAGE", language.c_str(), 1); // gettext asks this before the locale
    }
    setlocale(LC_ALL, "");
    bindtextdomain(domain(), folder.c_str());
    bind_textdomain_codeset(domain(), "UTF-8");
    g_started = true;
}

} // namespace vermilion
