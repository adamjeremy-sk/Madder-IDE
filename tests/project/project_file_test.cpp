// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for project.vpf: what it holds, its format versions, every refusal, a project's name, and
// the text of a new file.

#include <gtest/gtest.h>

#include <string>
#include <string_view>

#include "core/result.h"
#include "project/project_file.h"

namespace {

using vermilion::ProjectFile;
using vermilion::Result;

const std::string kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

Result<ProjectFile> parse(const std::string& text) {
    return vermilion::parse_project_file(text, "p.vpf");
}

// The message `text` is refused with, after "Could not read p.vpf: "; "read" when it is read.
std::string refusal(const std::string& text) {
    const Result<ProjectFile> got = parse(text);
    if (got.is_ok()) {
        return "read";
    }
    const std::string start = "Could not read p.vpf: ";
    const std::string& message = got.error().message;
    EXPECT_EQ(message.substr(0, start.size()), start);
    return message.substr(start.size());
}

// A file whose root has the attributes `attributes` and one name.
std::string with_root(const std::string& attributes) {
    return "<project" + attributes + "><name>A</name></project>";
}

std::string with_name(const std::string& name) {
    return "<project format=\"1\"><name>" + name + "</name></project>";
}

TEST(ProjectFileTest, ReadsTheName) {
    const Result<ProjectFile> got =
        parse(kHead + "<!-- ours --><project format=\"1\">\n  <!-- it -->\n"
                      "  <name>Weather &amp; <![CDATA[<APP>]]></name>\n</project>\n");
    ASSERT_TRUE(got.is_ok());
    EXPECT_EQ(got.value().name, "Weather & <APP>");
    EXPECT_EQ(got.value().format, 1);
    EXPECT_FALSE(got.value().newer);
}

TEST(ProjectFileTest, ANewFileIsTheOneShown) {
    const Result<std::string> text = vermilion::project_file_text("WeatherAPP");
    ASSERT_TRUE(text.is_ok());
    EXPECT_EQ(text.value(),
              kHead + "<project format=\"1\">\n  <name>WeatherAPP</name>\n</project>\n");
}

TEST(ProjectFileTest, EveryNameReadsBack) {
    for (const std::string name :
         {"a", "A & B", "<x>", "caf\xc3\xa9 \"1\"", "\xe6\x97\xa5\xe6\x9c\xac", "]]>", "a  b"}) {
        const Result<std::string> text = vermilion::project_file_text(name);
        ASSERT_TRUE(text.is_ok()) << name;
        const Result<ProjectFile> got = parse(text.value());
        ASSERT_TRUE(got.is_ok()) << name;
        EXPECT_EQ(got.value().name, name);
    }
    const Result<std::string> bad = vermilion::project_file_text(" a");
    ASSERT_FALSE(bad.is_ok());
    EXPECT_EQ(bad.error().message, "not a project name");
}

TEST(ProjectFileTest, ANewerFileIsReadForWhatIsKnown) {
    const Result<ProjectFile> got =
        parse("<project format=\"2\" colour=\"red\"><build>make</build><name>A</name></project>");
    ASSERT_TRUE(got.is_ok());
    EXPECT_EQ(got.value().name, "A");
    EXPECT_EQ(got.value().format, 2);
    EXPECT_TRUE(got.value().newer);
    EXPECT_EQ(refusal("<project format=\"9999\"><build/></project>"),
              "line 1, column 1: <name> missing");
    EXPECT_EQ(refusal("<project format=\"2\"><name>A\xe2\x80\xae</name></project>"),
              "line 1, column 21: value of <name> has a character not allowed");
}

TEST(ProjectFileTest, AKnownFileHoldsWhatIsListedOnly) {
    EXPECT_EQ(refusal("<project format=\"1\"><build>make</build><name>A</name></project>"),
              "line 1, column 21: <build> not allowed here");
    EXPECT_EQ(refusal(with_root(" format=\"1\" colour=\"red\"")),
              "line 1, column 1: attribute colour not allowed on <project>");
    EXPECT_EQ(refusal("<project format=\"1\"><name>A</name><name>B</name></project>"),
              "line 1, column 35: too many <name> (over 1)");
    EXPECT_EQ(refusal("<project format=\"1\"/>"), "line 1, column 1: <name> missing");
    for (const char* format : {"1", "2", "0"}) {
        EXPECT_EQ(refusal("<user format=\"" + std::string(format) + "\"><name>A</name></user>"),
                  "line 1, column 1: <user> not allowed here");
    }
}

TEST(ProjectFileTest, TheFormatIsAWholeNumber) {
    EXPECT_EQ(refusal(with_root("")), "line 1, column 1: attribute format missing on <project>");
    for (const char* bad :
         {"", "0", "01", "-1", "1.0", "a", "1 ", " 1", "10000", "1a", "\xd9\xa1"}) {
        EXPECT_EQ(refusal(with_root(" format=\"" + std::string(bad) + "\"")),
                  "line 1, column 1: value of attribute format on <project> not a format version")
            << bad;
    }
    EXPECT_EQ(refusal(with_root(" format=\"1\"")), "read");
    EXPECT_EQ(refusal(with_root(" format=\"10\"")), "read");
}

TEST(ProjectFileTest, ANameThatCannotBeIsRefusedAtItsPlace) {
    EXPECT_EQ(refusal(with_name("")), "line 1, column 21: value of <name> empty");
    EXPECT_EQ(refusal(with_name("   ")), "line 1, column 21: value of <name> empty");
    EXPECT_EQ(refusal(with_name(" a")),
              "line 1, column 21: value of <name> begins or ends with a space");
    EXPECT_EQ(refusal(with_name("a ")),
              "line 1, column 21: value of <name> begins or ends with a space");
    EXPECT_EQ(refusal(with_name("a\nb")),
              "line 1, column 21: value of <name> has a character not allowed");
    EXPECT_EQ(refusal(with_name(std::string(100, 'a'))), "read");
    EXPECT_EQ(refusal(with_name(std::string(101, 'a'))),
              "line 1, column 21: value of <name> too long (over 100 characters)");
}

TEST(ProjectFileTest, TheReadersRefusalsComeThrough) {
    EXPECT_EQ(refusal("<!DOCTYPE project>" + with_name("A")).substr(0, 7), "line 1,");
    EXPECT_EQ(refusal("<project format=\"1\"><name>A</name>\n<<<<<<< HEAD\n</project>"),
              "line 2, column 2: not well-formed (invalid token)");
    EXPECT_EQ(refusal(std::string(256 * 1024 + 1, ' ')), "file too large (over 256 KiB)");
    EXPECT_EQ(refusal(""), "line 1, column 1: no element found");
}

TEST(ProjectFileTest, ProjectNames) {
    std::string hundred;
    for (int i = 0; i < 100; ++i) {
        hundred += "\xc3\xa9";
    }
    EXPECT_TRUE(vermilion::is_project_name("a"));
    EXPECT_TRUE(vermilion::is_project_name("a b"));
    EXPECT_TRUE(vermilion::is_project_name(hundred));
    EXPECT_FALSE(vermilion::is_project_name(hundred + "e"));
    // A view is read to its own end, not to the end of the text it looks into.
    const std::string longer = hundred + "e";
    EXPECT_TRUE(vermilion::is_project_name(std::string_view(longer).substr(0, hundred.size())));
    for (const char* bad : {"", " ", " a", "a ", "a\tb", "a\n", "\xff", "\xe2\x80\x8b"}) {
        EXPECT_FALSE(vermilion::is_project_name(bad)) << bad;
    }
}

TEST(ProjectFileTest, TheFirstNameIsTheFolders) {
    EXPECT_EQ(vermilion::project_name_for("/home/ana/Projects/WeatherAPP"), "WeatherAPP");
    EXPECT_EQ(vermilion::project_name_for("/home/ana/my app/"), "my app");
    EXPECT_EQ(vermilion::project_name_for("/x/ \xe2\x80\xae"
                                          "a\tb\n "),
              "ab");
    EXPECT_EQ(vermilion::project_name_for("/"), "Project");
    EXPECT_EQ(vermilion::project_name_for("/x/  "), "Project");
    EXPECT_EQ(vermilion::project_name_for("/x/" + std::string(150, 'a')), std::string(100, 'a'));
    EXPECT_EQ(vermilion::project_name_for("/x/" + std::string(99, 'a') + " b"),
              std::string(99, 'a'));
    EXPECT_TRUE(vermilion::is_project_name(vermilion::project_name_for("/x/a\xff\xfe"
                                                                       "b")));
}

} // namespace
