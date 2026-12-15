// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The words of the project files' XML messages, put together from their parts.

#include "project/xml_messages.h"

#include <glib.h>

namespace vermilion {

namespace {

constexpr std::size_t kNameCharacters = 40;

std::string element_text(std::string_view element) {
    return "<" + xml_name_in_message(element) + ">";
}

} // namespace

std::string xml_read_message(const std::string& path, int line, int column,
                             const std::string& reason) {
    return "Could not read " + path + ": line " + std::to_string(line) + ", column " +
           std::to_string(column) + ": " + reason;
}

std::string xml_read_message(const std::string& path, const std::string& reason) {
    return "Could not read " + path + ": " + reason;
}

std::string xml_name_in_message(std::string_view name) {
    const char* end = nullptr;
    g_utf8_validate(name.data(), static_cast<gssize>(name.size()), &end);
    const char* p = name.data();
    int counted = 0;
    while (p < end && counted < static_cast<int>(kNameCharacters)) {
        const unsigned char byte = static_cast<unsigned char>(*p);
        if (byte < 0x20 || byte == 0x7f) {
            break;
        }
        p = g_utf8_next_char(p);
        ++counted;
    }
    std::string shown(name.data(), static_cast<std::size_t>(p - name.data()));
    if (p - name.data() < static_cast<std::ptrdiff_t>(name.size())) {
        shown += "\u2026";
    }
    return shown;
}

std::string xml_count_text(std::size_t count) {
    const std::string digits = std::to_string(count);
    std::string text;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        const std::size_t from_end = digits.size() - i;
        if (i != 0 && from_end % 3 == 0) {
            text += ',';
        }
        text += digits[i];
    }
    return text;
}

std::string xml_size_text(std::size_t bytes) {
    constexpr std::size_t kKiB = 1024;
    constexpr std::size_t kMiB = 1024 * 1024;
    if (bytes > 0 && bytes % kMiB == 0) {
        return xml_count_text(bytes / kMiB) + " MiB";
    }
    if (bytes > 0 && bytes % kKiB == 0) {
        return xml_count_text(bytes / kKiB) + " KiB";
    }
    return xml_count_text(bytes) + (bytes == 1 ? " byte" : " bytes");
}

std::string xml_too_large_reason(std::size_t max_bytes) {
    return "file too large (over " + xml_size_text(max_bytes) + ")";
}

std::string xml_too_deep_reason(int max_depth) {
    return "nested too deeply (over " + std::to_string(max_depth) +
           (max_depth == 1 ? " level)" : " levels)");
}

std::string xml_too_many_nodes_reason(std::size_t max_nodes) {
    return "too many nodes (over " + xml_count_text(max_nodes) + ")";
}

std::string xml_text_subject(std::string_view element) {
    return "text of " + element_text(element);
}

std::string xml_value_subject(std::string_view element) {
    return "value of " + element_text(element);
}

std::string xml_value_subject(std::string_view element, std::string_view attribute) {
    return "value of attribute " + xml_name_in_message(attribute) + " on " + element_text(element);
}

std::string xml_not_allowed_reason(std::string_view element) {
    return element_text(element) + " not allowed here";
}

std::string xml_attribute_not_allowed_reason(std::string_view element, std::string_view attribute) {
    return "attribute " + xml_name_in_message(attribute) + " not allowed on " +
           element_text(element);
}

std::string xml_missing_reason(std::string_view element) {
    return element_text(element) + " missing";
}

std::string xml_attribute_missing_reason(std::string_view element, std::string_view attribute) {
    return "attribute " + xml_name_in_message(attribute) + " missing on " + element_text(element);
}

std::string xml_too_many_reason(std::string_view element, std::size_t max_count) {
    return "too many " + element_text(element) + " (over " + xml_count_text(max_count) + ")";
}

std::string xml_text_not_allowed_reason(std::string_view element) {
    return "text not allowed in " + element_text(element);
}

std::string xml_too_long_reason(const std::string& subject, std::size_t max_length) {
    return subject + " too long (over " + xml_count_text(max_length) +
           (max_length == 1 ? " character)" : " characters)");
}

std::string xml_character_not_allowed_reason(const std::string& subject) {
    return subject + " has a character not allowed";
}

std::string xml_not_relative_path_reason(const std::string& subject) {
    return subject + " not a relative path inside the project";
}

std::string xml_not_utf8_reason(const std::string& subject) {
    return subject + " not valid UTF-8";
}

std::string xml_cannot_hold_reason(const std::string& subject) {
    return subject + " has a character XML cannot hold";
}

std::string xml_cannot_write_reason(std::string_view element) {
    return element_text(element) + " cannot be written as XML";
}

} // namespace vermilion
