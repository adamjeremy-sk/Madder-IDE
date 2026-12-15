// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The document tree of the project files' XML: elements, attributes, text, comments and
// processing instructions, kept as they were read.

#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace vermilion {

// What a node of the tree is.
enum class XmlKind {
    Element,     // name, attributes and children
    Text,        // text: character data and CDATA sections, entities and references replaced
    Comment,     // text: what lies between "<!--" and "-->"
    Instruction, // a processing instruction: name is its target and text its data
};

// One attribute of an element. A prefixed name such as "vs:name" is kept as it is written: there
// is no namespace processing.
struct XmlAttribute {
    std::string name;
    std::string value; // entities and character references replaced
};

// One node of the tree. Only an element has attributes and children. Line and column, both
// counted from 1, say where the node began in the file it was read from, for messages; they are 0
// in a node made in code.
struct XmlNode {
    XmlKind kind = XmlKind::Element;
    std::string name;
    std::string text;
    std::vector<XmlAttribute> attributes; // in the order of the file
    std::vector<XmlNode> children;        // in the order of the file
    int line = 0;
    int column = 0;
};

// A whole file: the comments and processing instructions before the root element, the root
// element and those after it. The XML declaration is not kept, since the writer writes its own.
struct XmlDocument {
    std::vector<XmlNode> before;
    XmlNode root;
    std::vector<XmlNode> after;
};

// An element named `name`, with no attributes or children.
XmlNode xml_element(std::string name);

// A text node holding `text`.
XmlNode xml_text(std::string text);

// The value of the attribute named `name` of `node`, or nullptr when it has none.
const std::string* xml_attribute(const XmlNode& node, std::string_view name);

// The first child element of `node` named `name`, or nullptr when it has none.
const XmlNode* xml_child(const XmlNode& node, std::string_view name);

// The text children of `node` joined in their order; comments, instructions and child elements are
// left out, so "<a>x<!--c-->y</a>" gives "xy".
std::string xml_text_of(const XmlNode& node);

// Whether `text` holds only XML white space (spaces, tabs, line feeds and carriage returns); true
// for the empty string.
bool xml_is_space(std::string_view text);

// Whether two nodes hold the same content: kind, name, text, the attributes in order and the
// children, compared all the way down. Line and column are not compared.
bool xml_same(const XmlNode& a, const XmlNode& b);

// Whether two documents hold the same content: the nodes before and after the root, and the root,
// compared as xml_same compares nodes.
bool xml_same(const XmlDocument& a, const XmlDocument& b);

} // namespace vermilion
