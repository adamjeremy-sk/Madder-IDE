// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the XML reader: what the tree keeps (elements, attributes, text, comments,
// instructions), the layout it drops and the places it records.

#include <gtest/gtest.h>

#include <string>

#include "core/result.h"
#include "project/xml_reader.h"
#include "project/xml_tree.h"

namespace {

using vermilion::Result;
using vermilion::XmlDocument;
using vermilion::XmlKind;
using vermilion::XmlLimits;
using vermilion::XmlNode;

const XmlLimits kRoomy{1024 * 1024, 32, 50000};

// The tree of `text`, read with kRoomy; the test fails when it is refused.
XmlDocument read(const std::string& text) {
    Result<XmlDocument> got = vermilion::read_xml(text, "test.vpf", kRoomy);
    EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
    return got.is_ok() ? std::move(got).value() : XmlDocument{};
}

TEST(XmlReader, AProjectFileIsReadIntoItsTree) {
    const XmlDocument doc = read("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                                 "<project format=\"1\">\n"
                                 "  <name>Weather</name>\n"
                                 "  <build/>\n"
                                 "</project>\n");
    EXPECT_TRUE(doc.before.empty());
    EXPECT_TRUE(doc.after.empty());
    const XmlNode& root = doc.root;
    EXPECT_EQ(root.kind, XmlKind::Element);
    EXPECT_EQ(root.name, std::string("project"));
    ASSERT_EQ(root.attributes.size(), 1u);
    EXPECT_EQ(root.attributes[0].name, std::string("format"));
    EXPECT_EQ(root.attributes[0].value, std::string("1"));
    ASSERT_EQ(root.children.size(), 2u);
    EXPECT_EQ(root.children[0].name, std::string("name"));
    ASSERT_EQ(root.children[0].children.size(), 1u);
    EXPECT_EQ(root.children[0].children[0].kind, XmlKind::Text);
    EXPECT_EQ(root.children[0].children[0].text, std::string("Weather"));
    EXPECT_EQ(root.children[1].name, std::string("build"));
    EXPECT_TRUE(root.children[1].children.empty());
}

TEST(XmlReader, AttributesKeepTheirOrder) {
    const XmlDocument doc = read("<a z=\"1\" a=\"2\" m=\"3\"/>");
    ASSERT_EQ(doc.root.attributes.size(), 3u);
    EXPECT_EQ(doc.root.attributes[0].name, std::string("z"));
    EXPECT_EQ(doc.root.attributes[1].name, std::string("a"));
    EXPECT_EQ(doc.root.attributes[2].name, std::string("m"));
    EXPECT_EQ(doc.root.attributes[2].value, std::string("3"));
}

TEST(XmlReader, CommentsAndInstructionsAreKeptWhereTheyAre) {
    const XmlDocument doc = read("<?xml version=\"1.0\"?>\n<!-- first -->\n<?style href=\"x\"?>\n"
                                 "<a><!--in--><?go now?></a>\n<!--last-->\n<?end?>\n");
    ASSERT_EQ(doc.before.size(), 2u);
    EXPECT_EQ(doc.before[0].kind, XmlKind::Comment);
    EXPECT_EQ(doc.before[0].text, std::string(" first "));
    EXPECT_EQ(doc.before[1].kind, XmlKind::Instruction);
    EXPECT_EQ(doc.before[1].name, std::string("style"));
    EXPECT_EQ(doc.before[1].text, std::string("href=\"x\""));
    ASSERT_EQ(doc.root.children.size(), 2u);
    EXPECT_EQ(doc.root.children[0].kind, XmlKind::Comment);
    EXPECT_EQ(doc.root.children[0].text, std::string("in"));
    EXPECT_EQ(doc.root.children[1].kind, XmlKind::Instruction);
    EXPECT_EQ(doc.root.children[1].name, std::string("go"));
    EXPECT_EQ(doc.root.children[1].text, std::string("now"));
    ASSERT_EQ(doc.after.size(), 2u);
    EXPECT_EQ(doc.after[0].text, std::string("last"));
    EXPECT_EQ(doc.after[1].name, std::string("end"));
    EXPECT_EQ(doc.after[1].text, std::string());
}

TEST(XmlReader, UnknownElementsAndPrefixedNamesAreKept) {
    const XmlDocument doc =
        read("<project><vs:name xmlns:vs=\"urn:x\" vs:lang=\"en\">W</vs:name><future/></project>");
    ASSERT_EQ(doc.root.children.size(), 2u);
    EXPECT_EQ(doc.root.children[0].name, std::string("vs:name"));
    ASSERT_EQ(doc.root.children[0].attributes.size(), 2u);
    EXPECT_EQ(doc.root.children[0].attributes[0].name, std::string("xmlns:vs"));
    EXPECT_EQ(doc.root.children[0].attributes[1].name, std::string("vs:lang"));
    EXPECT_EQ(doc.root.children[1].name, std::string("future"));
}

TEST(XmlReader, EntitiesReferencesAndCdataBecomeOneText) {
    const XmlDocument doc = read("<a>x &amp; y &lt;&#65;&#x42;<![CDATA[<c>&amp;]]>z</a>");
    ASSERT_EQ(doc.root.children.size(), 1u);
    EXPECT_EQ(doc.root.children[0].kind, XmlKind::Text);
    EXPECT_EQ(doc.root.children[0].text, std::string("x & y <AB<c>&amp;z"));
}

TEST(XmlReader, LineEndsAndAttributeValuesAreNormalisedAsXmlSays) {
    const XmlDocument doc = read("<a x=\"1\t2\n3&#10;4&#9;5\">p\r\nq\rr</a>");
    EXPECT_EQ(doc.root.attributes[0].value, std::string("1 2 3\n4\t5"));
    EXPECT_EQ(vermilion::xml_text_of(doc.root), std::string("p\nq\nr"));
}

TEST(XmlReader, TheLayoutBetweenElementsIsDropped) {
    const XmlDocument doc = read("<a>\n  <b>\n    <c/>\n  </b>\n  <!-- n -->\n\t<?p?>\r\n</a>");
    ASSERT_EQ(doc.root.children.size(), 3u);
    EXPECT_EQ(doc.root.children[0].name, std::string("b"));
    ASSERT_EQ(doc.root.children[0].children.size(), 1u);
    EXPECT_EQ(doc.root.children[0].children[0].name, std::string("c"));
    EXPECT_EQ(doc.root.children[1].kind, XmlKind::Comment);
    EXPECT_EQ(doc.root.children[2].kind, XmlKind::Instruction);
}

TEST(XmlReader, TheTextOfATextElementIsKeptExactly) {
    const XmlDocument doc = read("<a><n>  two  words </n><s> </s><m>\n  Weather\n</m><e></e></a>");
    ASSERT_EQ(doc.root.children.size(), 4u);
    EXPECT_EQ(vermilion::xml_text_of(doc.root.children[0]), std::string("  two  words "));
    EXPECT_EQ(vermilion::xml_text_of(doc.root.children[1]), std::string(" "));
    EXPECT_EQ(vermilion::xml_text_of(doc.root.children[2]), std::string("\n  Weather\n"));
    EXPECT_TRUE(doc.root.children[3].children.empty());
}

TEST(XmlReader, MixedTextKeepsEveryPieceAndItsSpaces) {
    const XmlDocument doc = read("<p>\n  Some <b>bold</b> <i>and</i>\n  more\n</p>");
    const XmlNode& p = doc.root;
    ASSERT_EQ(p.children.size(), 5u);
    EXPECT_EQ(p.children[0].text, std::string("\n  Some "));
    EXPECT_EQ(p.children[1].name, std::string("b"));
    EXPECT_EQ(p.children[2].kind, XmlKind::Text);
    EXPECT_EQ(p.children[2].text, std::string(" "));
    EXPECT_EQ(p.children[3].name, std::string("i"));
    EXPECT_EQ(p.children[4].text, std::string("\n  more\n"));
}

TEST(XmlReader, ACommentWithTextIsMixed) {
    const XmlDocument doc = read("<name>Weather<!-- old: Rain --></name>");
    ASSERT_EQ(doc.root.children.size(), 2u);
    EXPECT_EQ(doc.root.children[0].text, std::string("Weather"));
    EXPECT_EQ(doc.root.children[1].kind, XmlKind::Comment);
}

TEST(XmlReader, NodesKnowWhereTheyBegan) {
    const XmlDocument doc = read("<!--c-->\n<a x=\"1\">\n  <b>t</b>\n  <c/><!--d-->\n</a>");
    EXPECT_EQ(doc.before[0].line, 1);
    EXPECT_EQ(doc.before[0].column, 1);
    EXPECT_EQ(doc.root.line, 2);
    EXPECT_EQ(doc.root.column, 1);
    const XmlNode& b = doc.root.children[0];
    EXPECT_EQ(b.line, 3);
    EXPECT_EQ(b.column, 3);
    EXPECT_EQ(b.children[0].line, 3);
    EXPECT_EQ(b.children[0].column, 6);
    EXPECT_EQ(doc.root.children[1].line, 4);
    EXPECT_EQ(doc.root.children[1].column, 3);
    EXPECT_EQ(doc.root.children[2].kind, XmlKind::Comment);
    EXPECT_EQ(doc.root.children[2].column, 7);
}

TEST(XmlReader, ColumnsCountCharactersNotBytes) {
    // "<a>" then two e-acute letters (two bytes each), then "<b/>": b begins at column 6.
    const XmlDocument doc = read("<a>\xc3\xa9\xc3\xa9<b/></a>");
    ASSERT_EQ(doc.root.children.size(), 2u);
    EXPECT_EQ(doc.root.children[1].name, std::string("b"));
    EXPECT_EQ(doc.root.children[1].column, 6);
}

TEST(XmlReader, AUtf8ByteOrderMarkIsSkipped) {
    const XmlDocument doc = read("\xef\xbb\xbf<a><b/></a>");
    EXPECT_EQ(doc.root.name, std::string("a"));
    EXPECT_EQ(doc.root.column, 1);
    EXPECT_EQ(doc.root.children[0].column, 4);
}

TEST(XmlReader, NonAsciiTextAndNamesAreKept) {
    const XmlDocument doc =
        read("<n\xc3\xa9 \xc3\xa9=\"\xc3\xb6\">\xe6\x97\xa5\xe6\x9c\xac</n\xc3\xa9>");
    EXPECT_EQ(doc.root.name, std::string("n\xc3\xa9"));
    EXPECT_EQ(doc.root.attributes[0].name, std::string("\xc3\xa9"));
    EXPECT_EQ(doc.root.attributes[0].value, std::string("\xc3\xb6"));
    EXPECT_EQ(vermilion::xml_text_of(doc.root), std::string("\xe6\x97\xa5\xe6\x9c\xac"));
}

TEST(XmlReader, DeclaredUtf8AndAsciiAreReadInAnyCase) {
    EXPECT_EQ(read("<?xml version=\"1.0\" encoding=\"UTF-8\"?><a/>").root.name, std::string("a"));
    EXPECT_EQ(read("<?xml version=\"1.0\" encoding=\"utf-8\"?><a/>").root.name, std::string("a"));
    EXPECT_EQ(read("<?xml version=\"1.0\" encoding=\"US-ASCII\"?><a/>").root.name,
              std::string("a"));
    EXPECT_EQ(read("<?xml version=\"1.0\" encoding=\"us-ascii\"?><a/>").root.name,
              std::string("a"));
    EXPECT_EQ(read("<?xml version=\"1.0\" standalone=\"yes\"?><a/>").root.name, std::string("a"));
}

} // namespace
