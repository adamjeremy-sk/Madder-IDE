// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the XML document tree's helpers: making nodes, attributes, children, text and
// comparing trees.

#include <gtest/gtest.h>

#include <string>
#include <utility>

#include "project/xml_tree.h"

namespace {

using vermilion::XmlAttribute;
using vermilion::XmlDocument;
using vermilion::XmlKind;
using vermilion::XmlNode;

XmlNode comment(const std::string& text) {
    XmlNode node;
    node.kind = XmlKind::Comment;
    node.text = text;
    return node;
}

// <project format="1"><name>Weather</name><!-- c --><folder>src</folder><folder>docs</folder>
// </project>
XmlNode sample() {
    XmlNode project = vermilion::xml_element("project");
    project.attributes.push_back(XmlAttribute{"format", "1"});
    XmlNode name = vermilion::xml_element("name");
    name.children.push_back(vermilion::xml_text("Weather"));
    project.children.push_back(name);
    project.children.push_back(comment(" c "));
    XmlNode src = vermilion::xml_element("folder");
    src.children.push_back(vermilion::xml_text("src"));
    project.children.push_back(src);
    XmlNode docs = vermilion::xml_element("folder");
    docs.children.push_back(vermilion::xml_text("docs"));
    project.children.push_back(docs);
    return project;
}

TEST(XmlTree, AnElementIsEmptyAndHasNoPlace) {
    const XmlNode node = vermilion::xml_element("name");
    EXPECT_EQ(node.kind, XmlKind::Element);
    EXPECT_EQ(node.name, std::string("name"));
    EXPECT_TRUE(node.text.empty());
    EXPECT_TRUE(node.attributes.empty());
    EXPECT_TRUE(node.children.empty());
    EXPECT_EQ(node.line, 0);
    EXPECT_EQ(node.column, 0);
}

TEST(XmlTree, ATextNodeHoldsItsText) {
    const XmlNode node = vermilion::xml_text("a & b");
    EXPECT_EQ(node.kind, XmlKind::Text);
    EXPECT_TRUE(node.name.empty());
    EXPECT_EQ(node.text, std::string("a & b"));
}

TEST(XmlTree, AttributeIsFoundByName) {
    const XmlNode project = sample();
    const std::string* format = vermilion::xml_attribute(project, "format");
    ASSERT_NE(format, nullptr);
    EXPECT_EQ(*format, std::string("1"));
    EXPECT_EQ(vermilion::xml_attribute(project, "form"), nullptr);
    EXPECT_EQ(vermilion::xml_attribute(project, "formats"), nullptr);
}

TEST(XmlTree, TheFirstOfTwoAttributesWithOneNameIsFound) {
    XmlNode node = vermilion::xml_element("a");
    node.attributes.push_back(XmlAttribute{"x", "first"});
    node.attributes.push_back(XmlAttribute{"x", "second"});
    ASSERT_NE(vermilion::xml_attribute(node, "x"), nullptr);
    EXPECT_EQ(*vermilion::xml_attribute(node, "x"), std::string("first"));
}

TEST(XmlTree, TheFirstChildElementIsFoundByName) {
    const XmlNode project = sample();
    const XmlNode* folder = vermilion::xml_child(project, "folder");
    ASSERT_NE(folder, nullptr);
    EXPECT_EQ(vermilion::xml_text_of(*folder), std::string("src"));
    EXPECT_EQ(vermilion::xml_child(project, "build"), nullptr);
}

TEST(XmlTree, AChildIsAnElementNeverATextOrAComment) {
    XmlNode node = vermilion::xml_element("a");
    XmlNode text = vermilion::xml_text("x");
    text.name = "b";
    node.children.push_back(text);
    XmlNode note = comment("x");
    note.name = "b";
    node.children.push_back(note);
    EXPECT_EQ(vermilion::xml_child(node, "b"), nullptr);
}

TEST(XmlTree, TextOfJoinsTheTextChildrenOnly) {
    XmlNode node = vermilion::xml_element("a");
    node.children.push_back(vermilion::xml_text("x"));
    node.children.push_back(comment("not this"));
    XmlNode inner = vermilion::xml_element("b");
    inner.children.push_back(vermilion::xml_text("nor this"));
    node.children.push_back(inner);
    node.children.push_back(vermilion::xml_text("y"));
    EXPECT_EQ(vermilion::xml_text_of(node), std::string("xy"));
    EXPECT_EQ(vermilion::xml_text_of(vermilion::xml_element("empty")), std::string());
}

TEST(XmlTree, SpaceIsTheFourXmlWhiteSpaceCharactersOnly) {
    EXPECT_TRUE(vermilion::xml_is_space(""));
    EXPECT_TRUE(vermilion::xml_is_space(" \t\n\r"));
    EXPECT_FALSE(vermilion::xml_is_space(" x "));
    EXPECT_FALSE(vermilion::xml_is_space("\v"));
    EXPECT_FALSE(vermilion::xml_is_space("\f"));
    EXPECT_FALSE(vermilion::xml_is_space("\xc2\xa0")); // no-break space, U+00A0
    EXPECT_FALSE(vermilion::xml_is_space(std::string(1, '\0')));
}

TEST(XmlTree, ATreeIsTheSameAsItsCopy) {
    const XmlNode a = sample();
    XmlNode b = sample();
    b.line = 3;
    b.column = 7;
    b.children[0].line = 4;
    EXPECT_TRUE(vermilion::xml_same(a, b));
}

TEST(XmlTree, EveryPartOfANodeIsCompared) {
    const XmlNode a = sample();
    XmlNode b = sample();
    b.name = "projects";
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = sample();
    b.kind = XmlKind::Comment;
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = sample();
    b.text = "x";
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = sample();
    b.attributes[0].name = "version";
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = sample();
    b.attributes[0].value = "2";
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = sample();
    b.attributes.push_back(XmlAttribute{"extra", ""});
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = sample();
    b.children.pop_back();
    EXPECT_FALSE(vermilion::xml_same(a, b));
}

TEST(XmlTree, ChildrenAreComparedAllTheWayDown) {
    const XmlNode a = sample();
    XmlNode b = sample();
    b.children[0].children[0].text = "Rain";
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = sample();
    b.children[1].text = " d ";
    EXPECT_FALSE(vermilion::xml_same(a, b));
}

TEST(XmlTree, TheOrderOfAttributesAndChildrenCounts) {
    XmlNode a = vermilion::xml_element("a");
    a.attributes.push_back(XmlAttribute{"x", "1"});
    a.attributes.push_back(XmlAttribute{"y", "2"});
    XmlNode b = vermilion::xml_element("a");
    b.attributes.push_back(XmlAttribute{"y", "2"});
    b.attributes.push_back(XmlAttribute{"x", "1"});
    EXPECT_FALSE(vermilion::xml_same(a, b));

    const XmlNode c = sample();
    XmlNode d = sample();
    std::swap(d.children[2], d.children[3]);
    EXPECT_FALSE(vermilion::xml_same(c, d));
}

TEST(XmlTree, DocumentsCompareTheirThreeParts) {
    XmlDocument a;
    a.before.push_back(comment(" before "));
    a.root = sample();
    a.after.push_back(comment(" after "));
    XmlDocument b = a;
    EXPECT_TRUE(vermilion::xml_same(a, b));
    b.before.clear();
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = a;
    b.after[0].text = "x";
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = a;
    b.root.children.clear();
    EXPECT_FALSE(vermilion::xml_same(a, b));
    b = a;
    b.after.push_back(comment("y"));
    EXPECT_FALSE(vermilion::xml_same(a, b));
}

} // namespace
