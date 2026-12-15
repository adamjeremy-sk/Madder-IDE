// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The allowlist checker: a whole tree walked against the rules of its file, all or nothing.

#include "project/xml_allowlist.h"

#include <glib.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "project/xml_messages.h"

namespace vermilion {

namespace {

// The state of one check: the mode, the path shown in a message, and the first failure's message.
struct Check {
    XmlUnknown unknown;
    const std::string& path;
    std::string message;
};

// Records the first failure at `node` and says the check has failed.
bool fail(Check& check, const XmlNode& node, const std::string& reason) {
    check.message = xml_read_message(check.path, node.line, node.column, reason);
    return false;
}

// The rule of the attribute named `name` in `rule`, or nullptr when it has none.
const XmlAttributeRule* attribute_rule(const XmlElementRule& rule, std::string_view name) {
    for (const auto& attribute : rule.attributes) {
        if (attribute.name == name) {
            return &attribute;
        }
    }
    return nullptr;
}

// The rule of the child element named `name` in `rule`, or nullptr when it has none.
const XmlElementRule* child_rule(const XmlElementRule& rule, std::string_view name) {
    for (const auto& child : rule.children) {
        if (child.name == name) {
            return &child;
        }
    }
    return nullptr;
}

// A value's characters, then its length in characters, then, for a path, the path itself; the
// failure is reported at `element`, the value's own place.
bool check_value(Check& check, const XmlNode& element, const std::string& subject, XmlValue value,
                 std::size_t max_length, const std::string& text) {
    if (!xml_is_printable_text(text)) {
        return fail(check, element, xml_character_not_allowed_reason(subject));
    }
    if (static_cast<std::size_t>(g_utf8_strlen(text.c_str(), -1)) > max_length) {
        return fail(check, element, xml_too_long_reason(subject, max_length));
    }
    if (value == XmlValue::RelativePath && !xml_is_relative_path(text)) {
        return fail(check, element, xml_not_relative_path_reason(subject));
    }
    return true;
}

// One element against its rule, in the order the header gives: its attributes, then the rule's
// required ones, then its text, then its child elements, then the rule's children that are missing.
bool check_element(Check& check, const XmlNode& element, const XmlElementRule& rule) {
    for (const auto& attribute : element.attributes) {
        const XmlAttributeRule* found = attribute_rule(rule, attribute.name);
        if (found == nullptr) {
            if (check.unknown == XmlUnknown::Refuse) {
                return fail(check, element,
                            xml_attribute_not_allowed_reason(element.name, attribute.name));
            }
            continue;
        }
        if (!check_value(check, element, xml_value_subject(element.name, attribute.name),
                         found->value, found->max_length, attribute.value)) {
            return false;
        }
    }
    for (const auto& required : rule.attributes) {
        if (required.required && xml_attribute(element, required.name) == nullptr) {
            return fail(check, element, xml_attribute_missing_reason(element.name, required.name));
        }
    }
    if (rule.value == XmlValue::None) {
        for (const auto& child : element.children) {
            if (child.kind == XmlKind::Text && !xml_is_space(child.text)) {
                return fail(check, child, xml_text_not_allowed_reason(element.name));
            }
        }
    } else {
        if (!check_value(check, element, xml_value_subject(element.name), rule.value,
                         rule.max_length, xml_text_of(element))) {
            return false;
        }
    }
    std::vector<std::size_t> counts(rule.children.size(), 0);
    for (const auto& child : element.children) {
        if (child.kind != XmlKind::Element) {
            continue;
        }
        const XmlElementRule* found = child_rule(rule, child.name);
        if (found == nullptr) {
            if (check.unknown == XmlUnknown::Refuse) {
                return fail(check, child, xml_not_allowed_reason(child.name));
            }
            continue;
        }
        const std::size_t index = static_cast<std::size_t>(found - rule.children.data());
        ++counts[index];
        if (counts[index] > found->max_count) {
            return fail(check, child, xml_too_many_reason(child.name, found->max_count));
        }
        if (!check_element(check, child, *found)) {
            return false;
        }
    }
    for (std::size_t i = 0; i < rule.children.size(); ++i) {
        if (rule.children[i].min_count > 0 && counts[i] < rule.children[i].min_count) {
            return fail(check, element, xml_missing_reason(rule.children[i].name));
        }
    }
    return true;
}

} // namespace

Status check_xml(const XmlDocument& document, const XmlElementRule& root, XmlUnknown unknown,
                 const std::string& path) {
    Check check{unknown, path, {}};
    if (document.root.name != root.name) {
        check.message = xml_read_message(path, document.root.line, document.root.column,
                                         xml_not_allowed_reason(document.root.name));
        return Status::err(Error{check.message});
    }
    if (!check_element(check, document.root, root)) {
        return Status::err(Error{check.message});
    }
    return ok_status();
}

bool xml_is_printable_text(std::string_view text) {
    if (!g_utf8_validate_len(text.data(), text.size(), nullptr)) {
        return false;
    }
    const char* p = text.data();
    const char* end = text.data() + text.size();
    while (p < end) {
        const GUnicodeType type = g_unichar_type(g_utf8_get_char(p));
        if (type == G_UNICODE_CONTROL || type == G_UNICODE_FORMAT || type == G_UNICODE_UNASSIGNED ||
            type == G_UNICODE_PRIVATE_USE || type == G_UNICODE_SURROGATE ||
            type == G_UNICODE_LINE_SEPARATOR || type == G_UNICODE_PARAGRAPH_SEPARATOR) {
            return false;
        }
        p = g_utf8_next_char(p);
    }
    return true;
}

bool xml_is_relative_path(std::string_view path) {
    if (path.empty() || path.front() == '/') {
        return false;
    }
    std::size_t start = 0;
    for (std::size_t i = 0; i <= path.size(); ++i) {
        if (i == path.size() || path[i] == '/') {
            if (i - start == 2 && path[start] == '.' && path[start + 1] == '.') {
                return false;
            }
            start = i + 1;
        }
    }
    return true;
}

} // namespace vermilion
