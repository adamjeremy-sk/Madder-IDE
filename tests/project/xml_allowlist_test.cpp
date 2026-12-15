// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the allowlist checker, with a sample list: elements, attributes, counts, text and
// values, both modes, the order of the checks, and the printable-text and relative-path rules.

#include <gtest/gtest.h>

#include <string>

#include "core/result.h"
#include "project/xml_allowlist.h"
#include "project/xml_reader.h"
#include "project/xml_tree.h"

namespace {

using vermilion::Result;
using vermilion::Status;
using vermilion::XmlAttributeRule;
using vermilion::XmlDocument;
using vermilion::XmlElementRule;
using vermilion::XmlLimits;
using vermilion::XmlUnknown;
using vermilion::XmlValue;

// <project format="N">: one <name>, up to three <folder hidden="..."> paths, and an optional
// <build> holding one or two <command>s.
XmlElementRule sample_rule() {
    const XmlElementRule name{"name", 1, 1, XmlValue::Text, 100, {}, {}};
    const XmlElementRule folder{
        "folder", 0, 3, XmlValue::RelativePath, 200, {{"hidden", false, XmlValue::Text, 5}}, {}};
    const XmlElementRule command{"command", 1, 2, XmlValue::Text, 4096, {}, {}};
    const XmlElementRule build{"build", 0, 1, XmlValue::None, 0, {}, {command}};
    return XmlElementRule{"project",
                          1,
                          1,
                          XmlValue::None,
                          0,
                          {{"format", true, XmlValue::Text, 4}},
                          {name, folder, build}};
}

XmlDocument read(const std::string& text) {
    Result<XmlDocument> got = vermilion::read_xml(text, "p.vpf", XmlLimits{1 << 20, 32, 50000});
    EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
    return got.is_ok() ? std::move(got).value() : XmlDocument{};
}

// The failure `text` is refused with in `mode`, or empty when it passes.
std::string failure(const std::string& text, XmlUnknown mode = XmlUnknown::Refuse) {
    const Status got = vermilion::check_xml(read(text), sample_rule(), mode, "p.vpf");
    return got.is_ok() ? std::string() : got.error().message;
}

const std::string kGood = "<project format=\"1\">\n"
                          "  <!-- a comment anywhere -->\n"
                          "  <name>Weather<?note x?></name>\n"
                          "  <folder>src</folder>\n"
                          "  <folder hidden=\"yes\">build/out</folder>\n"
                          "  <build>\n"
                          "    <command>cmake --build build</command>\n"
                          "  </build>\n"
                          "</project>\n";

TEST(XmlAllowlist, AFileOnTheListPassesInBothModes) {
    EXPECT_EQ(failure(kGood), std::string());
    EXPECT_EQ(failure(kGood, XmlUnknown::Skip), std::string());
    EXPECT_EQ(failure("<project format=\"1\"><name>W</name></project>"), std::string());
}

TEST(XmlAllowlist, ARootWithAnotherNameIsRefusedInBothModes) {
    const std::string other = "<?xml version=\"1.0\"?>\n<workspace format=\"1\"/>";
    const std::string expected = "Could not read p.vpf: line 2, column 1: <workspace> not allowed "
                                 "here";
    EXPECT_EQ(failure(other), expected);
    EXPECT_EQ(failure(other, XmlUnknown::Skip), expected);
}

TEST(XmlAllowlist, AnElementNotOnTheListIsRefusedOrSkipped) {
    const std::string text = "<project format=\"1\">\n  <name>W</name>\n"
                             "  <future><deep>text</deep></future>\n</project>";
    EXPECT_EQ(failure(text),
              std::string("Could not read p.vpf: line 3, column 3: <future> not allowed here"));
    EXPECT_EQ(failure(text, XmlUnknown::Skip), std::string());
}

TEST(XmlAllowlist, AKnownElementInAnUnknownPlaceIsNotAllowedThere) {
    const std::string text = "<project format=\"1\"><name>W</name>"
                             "<build><command>c</command><name>x</name></build></project>";
    EXPECT_EQ(failure(text),
              std::string("Could not read p.vpf: line 1, column 62: <name> not allowed here"));
    EXPECT_EQ(failure(text, XmlUnknown::Skip), std::string());
}

TEST(XmlAllowlist, NothingInsideASkippedElementIsLookedAt) {
    const std::string text = "<project format=\"1\" next=\"\xe2\x80\xae\"><name>W</name>"
                             "<later>words<folder>/etc</folder><folder/><folder/><folder/>"
                             "</later></project>";
    EXPECT_EQ(failure(text, XmlUnknown::Skip), std::string());
}

TEST(XmlAllowlist, AnAttributeNotOnTheListIsRefusedOrSkipped) {
    const std::string text = "<project format=\"1\" colour=\"red\"><name>W</name></project>";
    EXPECT_EQ(failure(text),
              std::string("Could not read p.vpf: line 1, column 1: attribute colour not allowed "
                          "on <project>"));
    EXPECT_EQ(failure(text, XmlUnknown::Skip), std::string());
}

TEST(XmlAllowlist, MissingThingsAreRefusedAtTheirParent) {
    EXPECT_EQ(failure("<project><name>W</name></project>"),
              std::string("Could not read p.vpf: line 1, column 1: attribute format missing on "
                          "<project>"));
    EXPECT_EQ(failure("<project format=\"1\">\n  <folder>src</folder>\n</project>"),
              std::string("Could not read p.vpf: line 1, column 1: <name> missing"));
    EXPECT_EQ(
        failure("<project format=\"1\"><name>W</name>\n  <build/></project>", XmlUnknown::Skip),
        std::string("Could not read p.vpf: line 2, column 3: <command> missing"));
}

TEST(XmlAllowlist, TooManyIsRefusedAtTheFirstOnePast) {
    const std::string text = "<project format=\"1\"><name>W</name>\n<folder>a</folder>\n"
                             "<folder>b</folder>\n<folder>c</folder>\n<folder>d</folder>\n"
                             "<folder>e</folder></project>";
    EXPECT_EQ(failure(text),
              std::string("Could not read p.vpf: line 5, column 1: too many <folder> (over 3)"));
    EXPECT_EQ(
        failure("<project format=\"1\"><name>A</name>\n<name>B</name></project>", XmlUnknown::Skip),
        std::string("Could not read p.vpf: line 2, column 1: too many <name> (over 1)"));
}

TEST(XmlAllowlist, TextIsRefusedWhereNoValueIsAllowed) {
    EXPECT_EQ(failure("<project format=\"1\"><name>W</name>\n  stray words\n</project>"),
              std::string("Could not read p.vpf: line 1, column 35: text not allowed in "
                          "<project>"));
    EXPECT_EQ(failure("<project format=\"1\"><name>W</name><build>x<command>c</command></build>"
                      "</project>",
                      XmlUnknown::Skip),
              std::string("Could not read p.vpf: line 1, column 42: text not allowed in <build>"));
}

TEST(XmlAllowlist, AValueIsTheElementsTextJoined) {
    EXPECT_EQ(failure("<project format=\"1\"><name>We<!--x-->ather</name></project>"),
              std::string());
    const std::string long_name = "<project format=\"1\"><name>" + std::string(60, 'a') +
                                  "<!--x-->" + std::string(41, 'b') + "</name></project>";
    EXPECT_EQ(failure(long_name),
              std::string("Could not read p.vpf: line 1, column 21: value of <name> too long "
                          "(over 100 characters)"));
}

TEST(XmlAllowlist, LengthsCountCharacters) {
    std::string hundred;
    for (int i = 0; i < 100; ++i) {
        hundred += "\xc3\xa9";
    }
    EXPECT_EQ(failure("<project format=\"1\"><name>" + hundred + "</name></project>"),
              std::string());
    EXPECT_EQ(failure("<project format=\"1\"><name>" + hundred + "e</name></project>"),
              std::string("Could not read p.vpf: line 1, column 21: value of <name> too long "
                          "(over 100 characters)"));
    EXPECT_EQ(failure("<project format=\"12345\"><name>W</name></project>"),
              std::string("Could not read p.vpf: line 1, column 1: value of attribute format on "
                          "<project> too long (over 4 characters)"));
}

TEST(XmlAllowlist, CharactersNotAllowedInAValue) {
    const std::string refused = "Could not read p.vpf: line 1, column 21: value of <name> has a "
                                "character not allowed";
    for (const std::string& name :
         {std::string("Wea\xe2\x80\xaeher"), std::string("a\xe2\x80\x8b"), std::string("a&#9;b"),
          std::string("a&#10;b"), std::string("\xe2\x80\xa8"), std::string("\xee\x80\x80"),
          std::string("\xcd\xb8"), std::string("\xef\xbb\xbf"), std::string("\xc2\x85")}) {
        EXPECT_EQ(failure("<project format=\"1\"><name>" + name + "</name></project>"), refused)
            << name;
    }
    EXPECT_EQ(failure("<project format=\"1\"><name>W</name><folder hidden=\"a&#10;\">x</folder>"
                      "</project>"),
              std::string("Could not read p.vpf: line 1, column 35: value of attribute hidden on "
                          "<folder> has a character not allowed"));
}

TEST(XmlAllowlist, AFolderMustBeARelativePathInside) {
    const std::string tail = "</folder></project>";
    const std::string head = "<project format=\"1\"><name>W</name><folder>";
    EXPECT_EQ(failure(head + "/etc" + tail),
              std::string("Could not read p.vpf: line 1, column 35: value of <folder> not a "
                          "relative path inside the project"));
    EXPECT_EQ(failure(head + "../secrets" + tail),
              std::string("Could not read p.vpf: line 1, column 35: value of <folder> not a "
                          "relative path inside the project"));
    EXPECT_EQ(failure(head + tail),
              std::string("Could not read p.vpf: line 1, column 35: value of <folder> not a "
                          "relative path inside the project"));
    EXPECT_EQ(failure(head + "src/../.." + tail),
              std::string("Could not read p.vpf: line 1, column 35: value of <folder> not a "
                          "relative path inside the project"));
}

TEST(XmlAllowlist, TheChecksComeInTheirOrder) {
    // Attributes before text, text before children, children before what is missing.
    EXPECT_EQ(failure("<project colour=\"x\">words<future/></project>"),
              std::string("Could not read p.vpf: line 1, column 1: attribute colour not allowed "
                          "on <project>"));
    EXPECT_EQ(failure("<project>words<future/></project>"),
              std::string("Could not read p.vpf: line 1, column 1: attribute format missing on "
                          "<project>"));
    EXPECT_EQ(failure("<project format=\"1\"><future/>words</project>"),
              std::string("Could not read p.vpf: line 1, column 30: text not allowed in "
                          "<project>"));
    EXPECT_EQ(failure("<project format=\"1\"><future/></project>"),
              std::string("Could not read p.vpf: line 1, column 21: <future> not allowed here"));
    // A value's characters before its length, its length before its path.
    const std::string bad_and_long = "<project format=\"1\"><name>W</name><folder>/" +
                                     std::string(250, 'x') + "\xe2\x80\x8b</folder></project>";
    EXPECT_EQ(failure(bad_and_long),
              std::string("Could not read p.vpf: line 1, column 35: value of <folder> has a "
                          "character not allowed"));
    const std::string long_absolute = "<project format=\"1\"><name>W</name><folder>/" +
                                      std::string(250, 'x') + "</folder></project>";
    EXPECT_EQ(failure(long_absolute),
              std::string("Could not read p.vpf: line 1, column 35: value of <folder> too long "
                          "(over 200 characters)"));
}

TEST(XmlAllowlist, ANestedFailureIsFoundAllTheWayDown) {
    const std::string text = "<project format=\"1\"><name>W</name><build>\n"
                             "<command>a</command><command>b</command><command>c</command>"
                             "</build></project>";
    EXPECT_EQ(failure(text),
              std::string("Could not read p.vpf: line 2, column 41: too many <command> (over 2)"));
}

TEST(XmlAllowlist, ATreeMadeInCodeIsCheckedToo) {
    XmlDocument doc;
    doc.root = vermilion::xml_element("project");
    doc.root.attributes.push_back(vermilion::XmlAttribute{"format", "1"});
    vermilion::XmlNode name = vermilion::xml_element("name");
    name.children.push_back(vermilion::xml_text("W"));
    doc.root.children.push_back(name);
    doc.root.children.push_back(vermilion::xml_text("  \n"));
    EXPECT_TRUE(vermilion::check_xml(doc, sample_rule(), XmlUnknown::Refuse, "p.vpf").is_ok());
    doc.root.children.push_back(vermilion::xml_element("x"));
    const Status got = vermilion::check_xml(doc, sample_rule(), XmlUnknown::Refuse, "p.vpf");
    ASSERT_FALSE(got.is_ok());
    EXPECT_EQ(got.error().message,
              std::string("Could not read p.vpf: line 0, column 0: <x> not allowed here"));
}

TEST(XmlAllowlist, PrintableText) {
    for (const char* text : {"", "Weather App", "caf\xc3\xa9", "\xe6\x97\xa5\xe6\x9c\xac",
                             "a\xcc\x81", "\xf0\x9f\x98\x80", "\xc2\xa0", "!?#$%&*()[]{}"}) {
        EXPECT_TRUE(vermilion::xml_is_printable_text(text)) << text;
    }
    for (const char* text :
         {"\t", "a\nb", "\x7f", "\xc2\x9f", "\xe2\x80\x8b", "\xe2\x80\x8e", "\xe2\x80\xae",
          "\xe2\x81\xa6", "\xef\xbb\xbf", "\xc2\xad", "\xe2\x80\xa8", "\xe2\x80\xa9",
          "\xee\x80\x80", "\xcd\xb8", "\xff", "\xed\xa0\x80", "\xc1\x81", "\xe0\x80\xa0"}) {
        EXPECT_FALSE(vermilion::xml_is_printable_text(text)) << text;
    }
    EXPECT_FALSE(vermilion::xml_is_printable_text(std::string("a\0b", 3)));
}

TEST(XmlAllowlist, RelativePathsInside) {
    for (const char* path :
         {"src", "src/main.cpp", "./src", "a/./b", "a//b", "b/", "...", "..a", "a..", "~/x"}) {
        EXPECT_TRUE(vermilion::xml_is_relative_path(path)) << path;
    }
    for (const char* path :
         {"", "/", "/etc", "..", "../x", "a/../../b", "a/..", "a/../b", "./..", "a/../"}) {
        EXPECT_FALSE(vermilion::xml_is_relative_path(path)) << path;
    }
}

} // namespace
