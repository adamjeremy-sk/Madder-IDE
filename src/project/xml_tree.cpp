// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The document tree's small helpers: making nodes, finding attributes and children, joining text
// and comparing trees.

#include "project/xml_tree.h"

#include <cstddef>
#include <utility>

namespace vermilion {

namespace {

bool same_children(const std::vector<XmlNode>& a, const std::vector<XmlNode>& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (!xml_same(a[i], b[i])) {
            return false;
        }
    }
    return true;
}

} // namespace

XmlNode xml_element(std::string name) {
    XmlNode node;
    node.kind = XmlKind::Element;
    node.name = std::move(name);
    return node;
}

XmlNode xml_text(std::string text) {
    XmlNode node;
    node.kind = XmlKind::Text;
    node.text = std::move(text);
    return node;
}

const std::string* xml_attribute(const XmlNode& node, std::string_view name) {
    for (const auto& attribute : node.attributes) {
        if (attribute.name == name) {
            return &attribute.value;
        }
    }
    return nullptr;
}

const XmlNode* xml_child(const XmlNode& node, std::string_view name) {
    for (const auto& child : node.children) {
        if (child.kind == XmlKind::Element && child.name == name) {
            return &child;
        }
    }
    return nullptr;
}

std::string xml_text_of(const XmlNode& node) {
    std::string text;
    for (const auto& child : node.children) {
        if (child.kind == XmlKind::Text) {
            text += child.text;
        }
    }
    return text;
}

bool xml_is_space(std::string_view text) {
    for (char c : text) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            return false;
        }
    }
    return true;
}

bool xml_same(const XmlNode& a, const XmlNode& b) {
    if (a.kind != b.kind || a.name != b.name || a.text != b.text) {
        return false;
    }
    if (a.attributes.size() != b.attributes.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.attributes.size(); ++i) {
        if (a.attributes[i].name != b.attributes[i].name ||
            a.attributes[i].value != b.attributes[i].value) {
            return false;
        }
    }
    return same_children(a.children, b.children);
}

bool xml_same(const XmlDocument& a, const XmlDocument& b) {
    return same_children(a.before, b.before) && xml_same(a.root, b.root) &&
           same_children(a.after, b.after);
}

} // namespace vermilion
