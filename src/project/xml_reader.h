// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Reads the project files' XML with expat into a document tree, within limits on size, depth and
// nodes, refusing a DOCTYPE and every encoding but UTF-8.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "core/result.h"
#include "project/xml_tree.h"

namespace vermilion {

// The limits a file is read within; each project file passes its own (M3.2).
struct XmlLimits {
    std::size_t max_bytes = 0; // the whole file, checked before any of it is parsed
    int max_depth = 0;         // levels of elements, the root element being level 1
    // Elements, attributes, pieces of text, comments and processing instructions together, counted
    // as they are read: the line breaks and indentation between elements count as pieces of text.
    std::size_t max_nodes = 0;
};

// Reads `bytes`, the whole text of the file at `path` (used in messages only), into a tree. A file
// is refused, the error made by xml_read_message (project/xml_messages.h), when it
// - is larger than max_bytes: xml_too_large_reason, with no place;
// - begins with a UTF-16 or UTF-32 byte-order mark: kXmlEncodingReason, with no place;
// - is not well-formed XML: expat's own reason (XML_ErrorString), at expat's place;
// - has a DOCTYPE: kXmlDoctypeReason, so no entity is ever defined;
// - declares an encoding other than UTF-8 or US-ASCII (in any case): kXmlEncodingReason;
// - nests elements deeper than max_depth: xml_too_deep_reason, at the element too deep;
// - holds more than max_nodes nodes: xml_too_many_nodes_reason, at the node over the limit.
// Every place is the line and column, counted from 1, where expat was when it stopped, its column
// counted in characters. A UTF-8 byte-order mark is skipped, so a place on line 1 is as an editor
// shows it.
// The tree keeps every element, attribute (in its order), comment and processing instruction
// (the XML declaration is not one), and all text, with CDATA sections read as text and joined with
// the text around them, so that each run of text between two other nodes is one text node. One
// thing is dropped: in an element that holds child elements, comments or processing instructions
// and no text but white space (xml_is_space), that white space is the file's layout and is left
// out. Text in any other element is kept exactly: the text of an element that holds only text,
// and every piece of text of an element that mixes text with other nodes.
Result<XmlDocument> read_xml(std::string_view bytes, const std::string& path,
                             const XmlLimits& limits);

// Reads the file at `path` (a regular file only, through core/regular_file.h, a symbolic link
// followed) with read_xml. A file larger than max_bytes is refused before any of it is read;
// RegularFile's own errors ("Could not read PATH: REASON") are returned as they are.
Result<XmlDocument> read_xml_file(const std::string& path, const XmlLimits& limits);

} // namespace vermilion
