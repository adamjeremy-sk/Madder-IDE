// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The XML writer: a document tree laid out in Vermilion's own way, every string checked first.

#include "project/xml_writer.h"

#include <glib.h>

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

#include "project/xml_messages.h"

namespace vermilion {

namespace {

struct Writer {
    std::string text;
    bool refused = false;
    std::string reason;
};

// Records the first problem and says the writing must stop.
bool refuse(Writer& w, std::string reason) {
    if (!w.refused) {
        w.refused = true;
        w.reason = std::move(reason);
    }
    return false;
}

// The first problem of `text`, walking its bytes from the start: a NUL byte or a character XML
// cannot hold, or a run that is not valid UTF-8; none when it has no problem.
enum class TextProblem {
    None,
    CannotHold,
    NotUtf8,
};

TextProblem classify_text(std::string_view text) {
    const char* p = text.data();
    const char* end = text.data() + text.size();
    while (p < end) {
        if (*p == '\0') {
            return TextProblem::CannotHold;
        }
        const gunichar c = g_utf8_get_char_validated(p, static_cast<gssize>(end - p));
        if (c == (gunichar)-1 || c == (gunichar)-2) {
            return TextProblem::NotUtf8;
        }
        if (!xml_is_xml_char(static_cast<char32_t>(c))) {
            return TextProblem::CannotHold;
        }
        p = g_utf8_next_char(p);
    }
    return TextProblem::None;
}

// The reason for a text or value that is not valid UTF-8 or holds a character XML cannot hold.
std::string text_reason(TextProblem problem, const std::string& subject) {
    return problem == TextProblem::NotUtf8 ? xml_not_utf8_reason(subject)
                                           : xml_cannot_hold_reason(subject);
}

// Escapes `text` (or `value` when it is an attribute value), adding nothing to the rest of it.
std::string escape(std::string_view text, bool value) {
    std::string out;
    out.reserve(text.size());
    for (const char c : text) {
        if (c == '&') {
            out += "&amp;";
        } else if (c == '<') {
            out += "&lt;";
        } else if (c == '>') {
            out += "&gt;";
        } else if (c == '\r') {
            out += "&#13;";
        } else if (value && c == '"') {
            out += "&quot;";
        } else if (value && c == '\t') {
            out += "&#9;";
        } else if (value && c == '\n') {
            out += "&#10;";
        } else {
            out += c;
        }
    }
    return out;
}

// A comment or an instruction, inside the element named `element`; its text checked first.
bool write_node(Writer& w, const XmlNode& node, std::string_view element) {
    if (node.kind == XmlKind::Comment) {
        if (classify_text(node.text) != TextProblem::None ||
            node.text.find("--") != std::string::npos ||
            (!node.text.empty() && node.text.back() == '-')) {
            return refuse(w, xml_cannot_write_reason(element));
        }
        w.text += "<!--" + node.text + "-->";
        return true;
    }
    if (node.kind == XmlKind::Instruction) {
        const bool bad_name =
            !xml_is_xml_name(node.name) || g_ascii_strcasecmp(node.name.c_str(), "xml") == 0;
        const bool bad_text = node.text.find("?>") != std::string::npos ||
                              (!node.text.empty() && xml_is_space(node.text.substr(0, 1)));
        if (classify_text(node.text) != TextProblem::None || bad_name || bad_text) {
            return refuse(w, xml_cannot_write_reason(element));
        }
        w.text += "<?";
        w.text += node.name;
        if (!node.text.empty()) {
            w.text += ' ';
            w.text += node.text;
        }
        w.text += "?>";
        return true;
    }
    return refuse(w, xml_cannot_write_reason(element));
}

bool write_element(Writer& w, const XmlNode& element, int depth, bool in_line);

// One child of `element`, at `depth` and in line or not; an element, a text, or a comment or
// instruction, each checked before it is written.
bool write_child(Writer& w, const XmlNode& child, std::string_view element, int depth,
                 bool in_line) {
    if (child.kind == XmlKind::Element) {
        return write_element(w, child, depth, in_line);
    }
    if (child.kind == XmlKind::Text) {
        const TextProblem problem = classify_text(child.text);
        if (problem != TextProblem::None) {
            return refuse(w, text_reason(problem, xml_text_subject(element)));
        }
        w.text += escape(child.text, false);
        return true;
    }
    return write_node(w, child, element);
}

// An element at `depth`, in line or not; its name and attributes checked before anything is
// written, and every child in the order the file would hold them.
bool write_element(Writer& w, const XmlNode& element, int depth, bool in_line) {
    if (element.kind != XmlKind::Element || !xml_is_xml_name(element.name)) {
        return refuse(w, xml_cannot_write_reason(element.name));
    }
    for (const auto& attribute : element.attributes) {
        if (!xml_is_xml_name(attribute.name)) {
            return refuse(w, xml_cannot_write_reason(element.name));
        }
        for (const auto& earlier : element.attributes) {
            if (&earlier == &attribute) {
                break;
            }
            if (earlier.name == attribute.name) {
                return refuse(w, xml_cannot_write_reason(element.name));
            }
        }
        const TextProblem value_problem = classify_text(attribute.value);
        if (value_problem != TextProblem::None) {
            return refuse(
                w, text_reason(value_problem, xml_value_subject(element.name, attribute.name)));
        }
    }
    w.text += '<';
    w.text += element.name;
    for (const auto& attribute : element.attributes) {
        w.text += ' ';
        w.text += attribute.name;
        w.text += "=\"";
        w.text += escape(attribute.value, true);
        w.text += '"';
    }
    if (element.children.empty()) {
        w.text += "/>";
        return true;
    }
    w.text += '>';
    bool has_text = false;
    for (const auto& child : element.children) {
        if (child.kind == XmlKind::Text) {
            has_text = true;
            break;
        }
    }
    if (in_line || has_text) {
        for (const auto& child : element.children) {
            if (!write_child(w, child, element.name, depth, true)) {
                return false;
            }
        }
    } else {
        w.text += '\n';
        for (const auto& child : element.children) {
            for (int i = 0; i < depth + 1; ++i) {
                w.text += "  ";
            }
            if (!write_child(w, child, element.name, depth + 1, false)) {
                return false;
            }
            w.text += '\n';
        }
        for (int i = 0; i < depth; ++i) {
            w.text += "  ";
        }
    }
    w.text += "</";
    w.text += element.name;
    w.text += '>';
    return true;
}

} // namespace

Result<std::string> write_xml(const XmlDocument& document) {
    Writer w;
    w.text += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    const std::string_view root_name = document.root.name;
    for (const auto& node : document.before) {
        if (!write_node(w, node, root_name)) {
            return Result<std::string>::err({w.reason});
        }
        w.text += '\n';
    }
    if (!write_element(w, document.root, 0, false)) {
        return Result<std::string>::err({w.reason});
    }
    w.text += '\n';
    for (const auto& node : document.after) {
        if (!write_node(w, node, root_name)) {
            return Result<std::string>::err({w.reason});
        }
        w.text += '\n';
    }
    return Result<std::string>::ok(std::move(w.text));
}

bool xml_is_xml_char(char32_t c) {
    if (c == 0x9 || c == 0xA || c == 0xD) {
        return true;
    }
    if (c >= 0x20 && c <= 0xD7FF) {
        return true;
    }
    if (c >= 0xE000 && c <= 0xFFFD) {
        return true;
    }
    return c >= 0x10000 && c <= 0x10FFFF;
}

bool xml_is_xml_name(std::string_view name) {
    if (name.empty() || !g_utf8_validate(name.data(), static_cast<gssize>(name.size()), nullptr)) {
        return false;
    }
    struct Range {
        char32_t first;
        char32_t last;
    };
    static const Range kNameStart[] = {
        {':', ':'},       {'_', '_'},       {'A', 'Z'},       {'a', 'z'},
        {0x00C0, 0x00D6}, {0x00D8, 0x00F6}, {0x00F8, 0x02FF}, {0x0370, 0x037D},
        {0x037F, 0x1FFF}, {0x200C, 0x200D}, {0x2070, 0x218F}, {0x2C00, 0x2FEF},
        {0x3001, 0xD7FF}, {0xF900, 0xFDCF}, {0xFDF0, 0xFFFD}, {0x10000, 0xEFFFF}};
    static const Range kNameChar[] = {
        {':', ':'},       {'-', '-'},        {'.', '.'},       {'0', '9'},       {'_', '_'},
        {'A', 'Z'},       {'a', 'z'},        {0x00B7, 0x00B7}, {0x00C0, 0x00D6}, {0x00D8, 0x00F6},
        {0x00F8, 0x02FF}, {0x0300, 0x036F},  {0x0370, 0x037D}, {0x037F, 0x1FFF}, {0x200C, 0x200D},
        {0x203F, 0x2040}, {0x2070, 0x218F},  {0x2C00, 0x2FEF}, {0x3001, 0xD7FF}, {0xF900, 0xFDCF},
        {0xFDF0, 0xFFFD}, {0x10000, 0xEFFFF}};
    auto in_table = [](char32_t c, const Range* table, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i) {
            if (c >= table[i].first && c <= table[i].last) {
                return true;
            }
        }
        return false;
    };
    const char* p = name.data();
    const char* end = name.data() + name.size();
    char32_t c = static_cast<char32_t>(g_utf8_get_char(p));
    if (!in_table(c, kNameStart, sizeof(kNameStart) / sizeof(kNameStart[0]))) {
        return false;
    }
    p = g_utf8_next_char(p);
    while (p < end) {
        c = static_cast<char32_t>(g_utf8_get_char(p));
        if (!in_table(c, kNameChar, sizeof(kNameChar) / sizeof(kNameChar[0]))) {
            return false;
        }
        p = g_utf8_next_char(p);
    }
    return true;
}

} // namespace vermilion
