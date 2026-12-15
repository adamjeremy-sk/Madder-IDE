// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Writes a document tree as the project files' XML, in Vermilion's own layout.

#pragma once

#include <string>
#include <string_view>

#include "core/result.h"
#include "project/xml_tree.h"

namespace vermilion {

// The text of `document` in Vermilion's layout, the same bytes for the same tree on every machine:
// - the first line is <?xml version="1.0" encoding="UTF-8"?>, and every line ends with a line feed,
//   the last one included;
// - the nodes before the root, the root and the nodes after it each begin a line of their own;
// - an element with no children is written as <name/>, one holding only text on one line as
//   <name>text</name>, and one holding child elements, comments or instructions but no text
//   with each child on a line of its own, indented two spaces deeper than the element;
// - an element that mixes text with other nodes is written on its line with nothing added inside
//   it, so its text is unchanged, and so is everything inside it, at any depth;
// - attributes follow the name on its line, in their order, as name="value";
// - a comment is <!--text-->, an instruction <?name text?>, or <?name?> when its text is empty;
// - text escapes &, < and > as &amp;, &lt; and &gt;, and a carriage return as &#13;; a value also
//   escapes " as &quot;, a tab as &#9; and a line feed as &#10;, so reading gives them back.
// A tree read_xml made reads back as the same tree (xml_same), and is written again as the same
// bytes. A tree that XML cannot hold is not written; the reason, without a path (the caller adds
// it), names the element it is in:
// - text or a value that is not valid UTF-8: xml_not_utf8_reason with xml_text_subject or
//   xml_value_subject;
// - text or a value holding a character XML cannot hold (xml_is_xml_char; U+0000 among them):
//   xml_cannot_hold_reason with the same subjects;
// - a name that is not an XML name (xml_is_xml_name); two attributes of one element with the same
//   name; a comment holding "--" or ending in "-"; an instruction whose name is "xml" in any case
//   or whose text holds "?>" or begins with white space; a text or element node before or after
//   the root; a root that is not an element; or the text of a comment or an instruction that is
//   not valid UTF-8 or holds a character XML cannot hold: xml_cannot_write_reason, naming the
//   element (the root for a node before or after it).
// The first such problem in the order the file would be written is the one reported.
Result<std::string> write_xml(const XmlDocument& document);

// Whether `c` is a character an XML 1.0 file can hold: a tab, a line feed, a carriage return, or
// U+0020 to U+D7FF, U+E000 to U+FFFD or U+10000 to U+10FFFF.
bool xml_is_xml_char(char32_t c);

// Whether `name` is an XML 1.0 name (Fifth Edition): valid UTF-8, not empty, its first character
// a NameStartChar and the others NameChars. NameStartChar: ":", "_", A to Z, a to z, and U+00C0
// to U+00D6, U+00D8 to U+00F6, U+00F8 to U+02FF, U+0370 to U+037D, U+037F to U+1FFF, U+200C to
// U+200D, U+2070 to U+218F, U+2C00 to U+2FEF, U+3001 to U+D7FF, U+F900 to U+FDCF, U+FDF0 to
// U+FFFD, U+10000 to U+EFFFF. NameChar adds "-", ".", 0 to 9, U+00B7, U+0300 to U+036F and U+203F
// to U+2040.
bool xml_is_xml_name(std::string_view name);

} // namespace vermilion
