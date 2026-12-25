// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the main window shows when the program starts: a blank page or the tabs of the last quit.

#include "core/start_choice.h"

#include <cstddef>
#include <string>
#include <string_view>

namespace vermilion {

namespace {

std::string lower_ascii(std::string_view text) {
    std::string result(text);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
    }
    return result;
}

std::string_view trim_blanks(std::string_view text) {
    const auto is_blank = [](char c) { return c == ' ' || c == '\t'; };
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && is_blank(text[begin])) {
        ++begin;
    }
    while (end > begin && is_blank(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

} // namespace

const char* start_choice_id(StartChoice choice) {
    switch (choice) {
    case StartChoice::BlankPage:
        return "blank_page";
    case StartChoice::ReopenTabs:
        return "reopen_tabs";
    }
    return "blank_page";
}

StartChoice parse_start_choice(std::string_view text) {
    const std::string lower = lower_ascii(trim_blanks(text));
    if (lower == "reopen_tabs") {
        return StartChoice::ReopenTabs;
    }
    return StartChoice::BlankPage;
}

} // namespace vermilion
