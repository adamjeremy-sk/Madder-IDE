// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the XML writer: Vermilion's layout, escaping, the trees it refuses, and its checks of
// characters and names.

#include <gtest/gtest.h>

#include <string>

#include "core/result.h"
#include "project/xml_tree.h"
#include "project/xml_writer.h"

namespace {

using vermilion::Result;
using vermilion::XmlAttribute;
using vermilion::XmlDocument;
using vermilion::XmlKind;
using vermilion::XmlNode;

const std::string kDeclaration = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

XmlNode element_with_text(const std::string& name, const std::string& text) {
    XmlNode node = vermilion::xml_element(name);
    node.children.push_back(vermilion::xml_text(text));
    return node;
}

XmlNode other(XmlKind kind, const std::string& name, const std::string& text) {
    XmlNode node;
    node.kind = kind;
    node.name = name;
    node.text = text;
    return node;
}

XmlDocument document_of(XmlNode root) {
    XmlDocument doc;
    doc.root = std::move(root);
    return doc;
}

// The text `doc` is written as; the test fails when it is refused.
std::string written(const XmlDocument& doc) {
    const Result<std::string> got = vermilion::write_xml(doc);
    EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
    return got.is_ok() ? got.value() : std::string();
}

// The reason `doc` is refused with; empty when it is written.
std::string refusal(const XmlDocument& doc) {
    const Result<std::string> got = vermilion::write_xml(doc);
    return got.is_ok() ? std::string() : got.error().message;
}

TEST(XmlWriter, AProjectFileInVermilionsLayout) {
    XmlNode project = vermilion::xml_element("project");
    project.attributes.push_back(XmlAttribute{"format", "1"});
    project.children.push_back(element_with_text("name", "WeatherAPP"));
    XmlNode build = vermilion::xml_element("build");
    build.children.push_back(element_with_text("command", "cmake --build build"));
    project.children.push_back(build);
    project.children.push_back(vermilion::xml_element("empty"));
    EXPECT_EQ(written(document_of(project)), kDeclaration +
                                                 "<project format=\"1\">\n"
                                                 "  <name>WeatherAPP</name>\n"
                                                 "  <build>\n"
                                                 "    <command>cmake --build build</command>\n"
                                                 "  </build>\n"
                                                 "  <empty/>\n"
                                                 "</project>\n");
}

TEST(XmlWriter, AnEmptyRootIsOneLine) {
    EXPECT_EQ(written(document_of(vermilion::xml_element("a"))), kDeclaration + "<a/>\n");
}

TEST(XmlWriter, CommentsAndInstructionsTakeALineOfTheirOwn) {
    XmlNode root = vermilion::xml_element("a");
    root.children.push_back(other(XmlKind::Comment, "", " note "));
    root.children.push_back(other(XmlKind::Instruction, "go", "now"));
    root.children.push_back(vermilion::xml_element("b"));
    XmlDocument doc = document_of(root);
    doc.before.push_back(other(XmlKind::Comment, "", "first"));
    doc.before.push_back(other(XmlKind::Instruction, "style", "href=\"x\""));
    doc.after.push_back(other(XmlKind::Instruction, "end", ""));
    EXPECT_EQ(written(doc), kDeclaration + "<!--first-->\n"
                                           "<?style href=\"x\"?>\n"
                                           "<a>\n"
                                           "  <!-- note -->\n"
                                           "  <?go now?>\n"
                                           "  <b/>\n"
                                           "</a>\n"
                                           "<?end?>\n");
}

TEST(XmlWriter, MixedTextIsWrittenWithNothingAdded) {
    XmlNode p = vermilion::xml_element("p");
    p.children.push_back(vermilion::xml_text("\n  Some "));
    XmlNode b = vermilion::xml_element("b");
    b.children.push_back(vermilion::xml_element("c"));
    b.children.push_back(other(XmlKind::Comment, "", "x"));
    p.children.push_back(b);
    p.children.push_back(vermilion::xml_text(" more\n"));
    XmlNode root = vermilion::xml_element("doc");
    root.children.push_back(p);
    EXPECT_EQ(written(document_of(root)),
              kDeclaration + "<doc>\n  <p>\n  Some <b><c/><!--x--></b> more\n</p>\n</doc>\n");
}

TEST(XmlWriter, TextIsEscapedWhereXmlNeedsIt) {
    const XmlNode a = element_with_text("a", "x & y < z > w ]]> \"q\" 'r' \t tab\nline\rcr");
    EXPECT_EQ(written(document_of(a)),
              kDeclaration +
                  "<a>x &amp; y &lt; z &gt; w ]]&gt; \"q\" 'r' \t tab\nline&#13;cr</a>\n");
}

TEST(XmlWriter, ValuesAreEscapedSoTheyReadBackTheSame) {
    XmlNode a = vermilion::xml_element("a");
    a.attributes.push_back(XmlAttribute{"v", "& < > \" ' \t\n\r"});
    a.attributes.push_back(XmlAttribute{"empty", ""});
    EXPECT_EQ(written(document_of(a)),
              kDeclaration + "<a v=\"&amp; &lt; &gt; &quot; ' &#9;&#10;&#13;\" empty=\"\"/>\n");
}

TEST(XmlWriter, NonAsciiTextIsWrittenAsItIs) {
    XmlNode a = element_with_text("n\xc3\xa9", "\xe6\x97\xa5\xf0\x9f\x98\x80");
    a.attributes.push_back(XmlAttribute{"\xc3\xa9", "\xc3\xb6"});
    EXPECT_EQ(written(document_of(a)),
              kDeclaration +
                  "<n\xc3\xa9 \xc3\xa9=\"\xc3\xb6\">\xe6\x97\xa5\xf0\x9f\x98\x80</n\xc3\xa9>\n");
}

TEST(XmlWriter, TextThatIsNotUtf8IsRefused) {
    XmlNode root = vermilion::xml_element("project");
    root.children.push_back(element_with_text("name", "ok\xff"));
    EXPECT_EQ(refusal(document_of(root)), std::string("text of <name> not valid UTF-8"));
    XmlNode cut = element_with_text("name", "\xe6\x97");
    EXPECT_EQ(refusal(document_of(cut)), std::string("text of <name> not valid UTF-8"));
    XmlNode value = vermilion::xml_element("a");
    value.attributes.push_back(XmlAttribute{"b", "\xc0\xaf"}); // an overlong "/"
    EXPECT_EQ(refusal(document_of(value)),
              std::string("value of attribute b on <a> not valid UTF-8"));
}

TEST(XmlWriter, CharactersXmlCannotHoldAreRefused) {
    EXPECT_EQ(refusal(document_of(element_with_text("name", "a\x01"))),
              std::string("text of <name> has a character XML cannot hold"));
    EXPECT_EQ(refusal(document_of(element_with_text("name", std::string("a\0b", 3)))),
              std::string("text of <name> has a character XML cannot hold"));
    EXPECT_EQ(refusal(document_of(element_with_text("name", "\xef\xbf\xbe"))), // U+FFFE
              std::string("text of <name> has a character XML cannot hold"));
    XmlNode value = vermilion::xml_element("a");
    value.attributes.push_back(XmlAttribute{"b", "\x1b[2J"});
    EXPECT_EQ(refusal(document_of(value)),
              std::string("value of attribute b on <a> has a character XML cannot hold"));
}

TEST(XmlWriter, TheFirstProblemOfATextIsReported) {
    EXPECT_EQ(refusal(document_of(element_with_text("n", "\x01\xff"))),
              std::string("text of <n> has a character XML cannot hold"));
    EXPECT_EQ(refusal(document_of(element_with_text("n", "\xff\x01"))),
              std::string("text of <n> not valid UTF-8"));
}

TEST(XmlWriter, BadNamesAreRefused) {
    EXPECT_EQ(refusal(document_of(vermilion::xml_element("1a"))),
              std::string("<1a> cannot be written as XML"));
    EXPECT_EQ(refusal(document_of(vermilion::xml_element(""))),
              std::string("<> cannot be written as XML"));
    XmlNode root = vermilion::xml_element("a");
    root.children.push_back(vermilion::xml_element("b c"));
    EXPECT_EQ(refusal(document_of(root)), std::string("<b c> cannot be written as XML"));
    XmlNode attribute = vermilion::xml_element("a");
    attribute.attributes.push_back(XmlAttribute{"x=\"y\" z", "1"});
    EXPECT_EQ(refusal(document_of(attribute)), std::string("<a> cannot be written as XML"));
}

TEST(XmlWriter, TwoAttributesWithOneNameAreRefused) {
    XmlNode a = vermilion::xml_element("a");
    a.attributes.push_back(XmlAttribute{"x", "1"});
    a.attributes.push_back(XmlAttribute{"y", "2"});
    a.attributes.push_back(XmlAttribute{"x", "3"});
    EXPECT_EQ(refusal(document_of(a)), std::string("<a> cannot be written as XML"));
}

TEST(XmlWriter, CommentsXmlCannotHoldAreRefused) {
    for (const std::string& text : {std::string("a--b"), std::string("a-"), std::string("-"),
                                    std::string("\x01"), std::string("\xff")}) {
        XmlNode root = vermilion::xml_element("a");
        root.children.push_back(other(XmlKind::Comment, "", text));
        EXPECT_EQ(refusal(document_of(root)), std::string("<a> cannot be written as XML")) << text;
    }
    XmlNode fine = vermilion::xml_element("a");
    fine.children.push_back(other(XmlKind::Comment, "", "-a- b"));
    EXPECT_EQ(refusal(document_of(fine)), std::string());
}

TEST(XmlWriter, InstructionsXmlCannotHoldAreRefused) {
    const XmlNode bad[] = {
        other(XmlKind::Instruction, "xml", "v"),     other(XmlKind::Instruction, "XmL", "v"),
        other(XmlKind::Instruction, "go", "a ?> b"), other(XmlKind::Instruction, "go", " lead"),
        other(XmlKind::Instruction, "1go", "v"),     other(XmlKind::Instruction, "", "v")};
    for (const XmlNode& node : bad) {
        XmlDocument doc = document_of(vermilion::xml_element("root"));
        doc.after.push_back(node);
        EXPECT_EQ(refusal(doc), std::string("<root> cannot be written as XML")) << node.name;
    }
    XmlDocument fine = document_of(vermilion::xml_element("root"));
    fine.after.push_back(other(XmlKind::Instruction, "xml-stylesheet", "a? >b"));
    EXPECT_EQ(refusal(fine), std::string());
}

TEST(XmlWriter, OnlyCommentsAndInstructionsGoOutsideTheRoot) {
    XmlDocument text = document_of(vermilion::xml_element("root"));
    text.before.push_back(vermilion::xml_text("x"));
    EXPECT_EQ(refusal(text), std::string("<root> cannot be written as XML"));
    XmlDocument element = document_of(vermilion::xml_element("root"));
    element.after.push_back(vermilion::xml_element("second"));
    EXPECT_EQ(refusal(element), std::string("<root> cannot be written as XML"));
    XmlDocument not_element = document_of(vermilion::xml_text("x"));
    EXPECT_EQ(refusal(not_element), std::string("<> cannot be written as XML"));
    XmlNode named = vermilion::xml_text("x");
    named.name = "root";
    EXPECT_EQ(refusal(document_of(named)), std::string("<root> cannot be written as XML"));
}

TEST(XmlWriter, TheFirstProblemInWrittenOrderIsReported) {
    XmlNode root = vermilion::xml_element("root");
    root.children.push_back(element_with_text("first", "\x01"));
    root.children.push_back(element_with_text("second", "\xff"));
    XmlDocument doc = document_of(root);
    EXPECT_EQ(refusal(doc), std::string("text of <first> has a character XML cannot hold"));
    doc.before.push_back(other(XmlKind::Comment, "", "--"));
    EXPECT_EQ(refusal(doc), std::string("<root> cannot be written as XML"));
}

TEST(XmlWriter, TheCharactersAnXmlFileCanHold) {
    EXPECT_FALSE(vermilion::xml_is_xml_char(0x0));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0x8));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0x9));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0xA));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0xB));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0xC));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0xD));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0x1F));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0x20));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0xD7FF));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0xD800));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0xDFFF));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0xE000));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0xFFFD));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0xFFFE));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0xFFFF));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0x10000));
    EXPECT_TRUE(vermilion::xml_is_xml_char(0x10FFFF));
    EXPECT_FALSE(vermilion::xml_is_xml_char(0x110000));
}

TEST(XmlWriter, XmlNamesAsTheFifthEditionSays) {
    for (const char* name : {"a", "_x", ":x", "a-b.c1", "vs:name", "\xc3\xa9",
                             "a\xc2\xb7"
                             "b",
                             "a\xcc\x80", "\xe2\x81\xb0", "\xf0\x90\x80\x80", "\xf3\xaf\xbf\xbf"}) {
        EXPECT_TRUE(vermilion::xml_is_xml_name(name)) << name;
    }
    for (const char* name : {"", "1a", "-a", ".a", "a b", "a\xff",
                             "\xc2\xb7"
                             "a",
                             "\xcc\x80"
                             "a",
                             "\xc3\x97", "\xc3\xb7", "\xcd\xbe", "\xef\xbf\xbf", "\xf3\xb0\x80\x80",
                             "a<", "a&b", "a\"", "a/", "a="}) {
        EXPECT_FALSE(vermilion::xml_is_xml_name(name)) << name;
    }
}

} // namespace
