// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The messages about printing.

#include "core/print_messages.h"

#include <cstddef>
#include <string>

namespace vermilion {

namespace {

std::string quoted(const std::string& title) {
    return "\u201c" + title + "\u201d";
}

std::string pages_text(std::size_t pages) {
    return std::to_string(pages) + (pages == 1 ? " page" : " pages");
}

} // namespace

std::string printed_message(const std::string& title, std::size_t pages) {
    return "Printed " + quoted(title) + ": " + pages_text(pages) + ".";
}

std::string printed_to_file_message(const std::string& title, const std::string& path,
                                    std::size_t pages) {
    return "Printed " + quoted(title) + " to " + path + ": " + pages_text(pages) + ".";
}

std::string print_failed_message(const std::string& title) {
    return "Could not print " + quoted(title);
}

std::string still_printing_message(const std::string& title) {
    return quoted(title) + " is still being printed.";
}

std::string closing_after_print_message(const std::string& title) {
    return "Printing " + quoted(title) + ", then closing. Close again to stop now.";
}

} // namespace vermilion
