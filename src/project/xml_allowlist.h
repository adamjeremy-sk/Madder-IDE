// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The allowlist of a project file: which elements and attributes it may hold, where, how many,
// and what their values may be, checked on the whole tree before anything uses it.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "project/xml_tree.h"

namespace vermilion {

// What a value may hold.
enum class XmlValue {
    None,         // an element that holds no text (only elements, comments and instructions)
    Text,         // one line of printable characters (xml_is_printable_text)
    RelativePath, // as Text, and a relative path inside the project (xml_is_relative_path)
};

// An attribute an element may have.
struct XmlAttributeRule {
    std::string name;
    bool required = false;
    XmlValue value = XmlValue::Text;
    std::size_t max_length = 0; // in characters
};

// An element that may appear in its parent, and what it may hold.
struct XmlElementRule {
    std::string name;
    std::size_t min_count = 0; // fewer in the parent: "<x> missing"
    std::size_t max_count = 1; // more in the parent: "too many <x> (over N)"
    XmlValue value = XmlValue::None;
    std::size_t max_length = 0; // in characters, for a value
    std::vector<XmlAttributeRule> attributes;
    std::vector<XmlElementRule> children;
};

// What the checker does with an element or attribute that is not on the list.
enum class XmlUnknown {
    Refuse, // a file of a format version this Vermilion knows: it refuses the file
    Skip,   // a file of a newer version: it is passed over, and nothing inside it is looked at
};

// Checks the whole of `document` against `root`, the rule of its root element, and stops at the
// first failure: "Could not read PATH: line L, column C: REASON" (xml_read_message, the reasons
// of project/xml_messages.h), at the node that failed or, for something missing, at the element
// that misses it. Comments and instructions are never checked. A root with another name than
// root.name is refused in both modes (xml_not_allowed_reason); the root's own counts are not
// checked. For each element, against its rule, in this order:
// 1. its attributes in their order: one not on the rule's list is refused
//    (xml_attribute_not_allowed_reason) or skipped; one on it has its value checked as below, the
//    subject xml_value_subject(element, attribute);
// 2. the rule's required attributes in the rule's order: a missing one is refused
//    (xml_attribute_missing_reason);
// 3. its text: with XmlValue::None, a text child that is not white space only (xml_is_space) is
//    refused at that text (xml_text_not_allowed_reason); otherwise xml_text_of(element) is
//    checked as below, the subject xml_value_subject(element);
// 4. its child elements in their order: one not on the rule's list is refused
//    (xml_not_allowed_reason) or skipped; one on it is counted, refused at the first one past
//    max_count (xml_too_many_reason), and checked against its own rule, all the way down;
// 5. the rule's children in the rule's order: one that appears fewer than min_count times is
//    refused (xml_missing_reason).
// A value is checked for its characters first (xml_is_printable_text, else
// xml_character_not_allowed_reason), then its length (over max_length characters:
// xml_too_long_reason), then, for XmlValue::RelativePath, its path (xml_is_relative_path, else
// xml_not_relative_path_reason).
Status check_xml(const XmlDocument& document, const XmlElementRule& root, XmlUnknown unknown,
                 const std::string& path);

// Whether `text` is valid UTF-8 made only of printable characters: no control or format
// character (U+0000 to U+001F, U+007F to U+009F, the invisible and right-to-left marks such as
// U+200B, U+200E, U+202E and U+2066, U+FEFF), no unassigned, private-use or surrogate code point,
// and no line or paragraph separator (U+2028, U+2029). Spaces, letters, marks, digits, punctuation
// and symbols are printable. The empty text is printable.
bool xml_is_printable_text(std::string_view text);

// Whether `path` is a relative path inside the project, judged on its text: not empty, not
// beginning with "/", and with no part that is ".." (parts are separated by "/"). "src",
// "src/main.cpp", "./src" and "a/./b" are; "", "/etc", "..", "../x", "a/../../b" and "a/.." are
// not.
bool xml_is_relative_path(std::string_view path);

} // namespace vermilion
