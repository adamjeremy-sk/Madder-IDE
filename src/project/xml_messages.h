// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The words of the project files' XML messages: expat's own for malformed XML, and short phrases
// in its style for the limits, the allowlist and the writer.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace vermilion {

// "Could not read PATH: line LINE, column COLUMN: REASON"; line and column are counted from 1.
std::string xml_read_message(const std::string& path, int line, int column,
                             const std::string& reason);

// "Could not read PATH: REASON", for a refusal that has no place in the file (its size).
std::string xml_read_message(const std::string& path, const std::string& reason);

// A name from a file as a message shows it: its first 40 characters, and an ellipsis (U+2026)
// after them when it is longer. It is also cut, with the ellipsis, at its first byte that is not
// valid UTF-8 and at its first control character (below U+0020, or U+007F), so a message never
// carries either.
std::string xml_name_in_message(std::string_view name);

// A count with a comma between each group of three digits: "16", "10,000", "1,048,576".
std::string xml_count_text(std::size_t count);

// A size as the limits name it: "256 KiB" for whole kibibytes, "1 MiB" for whole mebibytes, else
// "N bytes" ("1 byte"); N as xml_count_text writes it.
std::string xml_size_text(std::size_t bytes);

// The reader's own reasons.
inline constexpr const char* kXmlDoctypeReason = "DOCTYPE not allowed";
inline constexpr const char* kXmlEncodingReason = "encoding not UTF-8";

// "file too large (over 256 KiB)", the size as xml_size_text writes it.
std::string xml_too_large_reason(std::size_t max_bytes);

// "nested too deeply (over 16 levels)"; "level" for 1.
std::string xml_too_deep_reason(int max_depth);

// "too many nodes (over 10,000)".
std::string xml_too_many_nodes_reason(std::size_t max_nodes);

// The subject of a reason about a text or a value. Every name in a reason, here and below, goes
// through xml_name_in_message, and an element's name is shown between "<" and ">".
// "text of <x>".
std::string xml_text_subject(std::string_view element);

// "value of <x>".
std::string xml_value_subject(std::string_view element);

// "value of attribute y on <x>".
std::string xml_value_subject(std::string_view element, std::string_view attribute);

// The allowlist's reasons.
// "<x> not allowed here".
std::string xml_not_allowed_reason(std::string_view element);

// "attribute y not allowed on <x>".
std::string xml_attribute_not_allowed_reason(std::string_view element, std::string_view attribute);

// "<x> missing".
std::string xml_missing_reason(std::string_view element);

// "attribute y missing on <x>".
std::string xml_attribute_missing_reason(std::string_view element, std::string_view attribute);

// "too many <x> (over 50)".
std::string xml_too_many_reason(std::string_view element, std::size_t max_count);

// "text not allowed in <x>".
std::string xml_text_not_allowed_reason(std::string_view element);

// "SUBJECT too long (over 100 characters)"; "character" for 1.
std::string xml_too_long_reason(const std::string& subject, std::size_t max_length);

// "SUBJECT has a character not allowed".
std::string xml_character_not_allowed_reason(const std::string& subject);

// "SUBJECT not a relative path inside the project".
std::string xml_not_relative_path_reason(const std::string& subject);

// The writer's reasons, for a tree it cannot write.
// "SUBJECT not valid UTF-8".
std::string xml_not_utf8_reason(const std::string& subject);

// "SUBJECT has a character XML cannot hold".
std::string xml_cannot_hold_reason(const std::string& subject);

// "<x> cannot be written as XML".
std::string xml_cannot_write_reason(std::string_view element);

} // namespace vermilion
