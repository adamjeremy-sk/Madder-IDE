// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the words of the project files' XML messages.

#include <gtest/gtest.h>

#include <string>

#include "project/xml_messages.h"

namespace {

const std::string kEllipsis = "\xe2\x80\xa6"; // U+2026

TEST(XmlMessages, AReadMessageWithAPlace) {
    EXPECT_EQ(vermilion::xml_read_message("/p/.vermilion/project.vpf", 3, 14, "mismatched tag"),
              std::string("Could not read /p/.vermilion/project.vpf: line 3, column 14: "
                          "mismatched tag"));
}

TEST(XmlMessages, AReadMessageWithoutAPlace) {
    EXPECT_EQ(vermilion::xml_read_message("user.vpf", "file too large (over 1 MiB)"),
              std::string("Could not read user.vpf: file too large (over 1 MiB)"));
}

TEST(XmlMessages, AShortNameIsShownWhole) {
    EXPECT_EQ(vermilion::xml_name_in_message("name"), std::string("name"));
    EXPECT_EQ(vermilion::xml_name_in_message(""), std::string());
    EXPECT_EQ(vermilion::xml_name_in_message("vs:name"), std::string("vs:name"));
}

TEST(XmlMessages, ANameIsCutAtFortyCharacters) {
    const std::string forty(40, 'a');
    EXPECT_EQ(vermilion::xml_name_in_message(forty), forty);
    EXPECT_EQ(vermilion::xml_name_in_message(forty + "b"), forty + kEllipsis);
    EXPECT_EQ(vermilion::xml_name_in_message(std::string(500, 'c')),
              std::string(40, 'c') + kEllipsis);
}

TEST(XmlMessages, CharactersNotBytesAreCounted) {
    std::string forty;
    for (int i = 0; i < 40; ++i) {
        forty += "\xc3\xa9"; // e with an acute accent, two bytes
    }
    EXPECT_EQ(vermilion::xml_name_in_message(forty), forty);
    EXPECT_EQ(vermilion::xml_name_in_message(forty + "\xc3\xa9"), forty + kEllipsis);
}

TEST(XmlMessages, ANameIsCutAtABadByteOrAControlCharacter) {
    EXPECT_EQ(vermilion::xml_name_in_message("ab\xff"
                                             "cd"),
              std::string("ab") + kEllipsis);
    EXPECT_EQ(vermilion::xml_name_in_message("ab\xc3"), std::string("ab") + kEllipsis);
    EXPECT_EQ(vermilion::xml_name_in_message("ab\x1b[2Jcd"), std::string("ab") + kEllipsis);
    EXPECT_EQ(vermilion::xml_name_in_message("ab\ncd"), std::string("ab") + kEllipsis);
    EXPECT_EQ(vermilion::xml_name_in_message("ab\x7f"
                                             "cd"),
              std::string("ab") + kEllipsis);
    EXPECT_EQ(vermilion::xml_name_in_message(std::string("ab\0cd", 5)),
              std::string("ab") + kEllipsis);
    EXPECT_EQ(vermilion::xml_name_in_message("\x01"), kEllipsis);
}

TEST(XmlMessages, CountsHaveACommaEveryThreeDigits) {
    EXPECT_EQ(vermilion::xml_count_text(0), std::string("0"));
    EXPECT_EQ(vermilion::xml_count_text(16), std::string("16"));
    EXPECT_EQ(vermilion::xml_count_text(999), std::string("999"));
    EXPECT_EQ(vermilion::xml_count_text(1000), std::string("1,000"));
    EXPECT_EQ(vermilion::xml_count_text(10000), std::string("10,000"));
    EXPECT_EQ(vermilion::xml_count_text(50000), std::string("50,000"));
    EXPECT_EQ(vermilion::xml_count_text(123456), std::string("123,456"));
    EXPECT_EQ(vermilion::xml_count_text(1048576), std::string("1,048,576"));
}

TEST(XmlMessages, SizesInKibibytesMebibytesOrBytes) {
    EXPECT_EQ(vermilion::xml_size_text(256 * 1024), std::string("256 KiB"));
    EXPECT_EQ(vermilion::xml_size_text(1024 * 1024), std::string("1 MiB"));
    EXPECT_EQ(vermilion::xml_size_text(1536 * 1024), std::string("1,536 KiB"));
    EXPECT_EQ(vermilion::xml_size_text(1024), std::string("1 KiB"));
    EXPECT_EQ(vermilion::xml_size_text(1000), std::string("1,000 bytes"));
    EXPECT_EQ(vermilion::xml_size_text(1025), std::string("1,025 bytes"));
    EXPECT_EQ(vermilion::xml_size_text(1), std::string("1 byte"));
    EXPECT_EQ(vermilion::xml_size_text(0), std::string("0 bytes"));
}

TEST(XmlMessages, TheReadersReasons) {
    EXPECT_STREQ(vermilion::kXmlDoctypeReason, "DOCTYPE not allowed");
    EXPECT_STREQ(vermilion::kXmlEncodingReason, "encoding not UTF-8");
    EXPECT_EQ(vermilion::xml_too_large_reason(256 * 1024),
              std::string("file too large (over 256 KiB)"));
    EXPECT_EQ(vermilion::xml_too_large_reason(1024 * 1024),
              std::string("file too large (over 1 MiB)"));
    EXPECT_EQ(vermilion::xml_too_deep_reason(16),
              std::string("nested too deeply (over 16 levels)"));
    EXPECT_EQ(vermilion::xml_too_deep_reason(1), std::string("nested too deeply (over 1 level)"));
    EXPECT_EQ(vermilion::xml_too_many_nodes_reason(10000),
              std::string("too many nodes (over 10,000)"));
}

TEST(XmlMessages, TheSubjects) {
    EXPECT_EQ(vermilion::xml_text_subject("name"), std::string("text of <name>"));
    EXPECT_EQ(vermilion::xml_value_subject("name"), std::string("value of <name>"));
    EXPECT_EQ(vermilion::xml_value_subject("project", "format"),
              std::string("value of attribute format on <project>"));
}

TEST(XmlMessages, TheAllowlistsReasons) {
    EXPECT_EQ(vermilion::xml_not_allowed_reason("x"), std::string("<x> not allowed here"));
    EXPECT_EQ(vermilion::xml_attribute_not_allowed_reason("x", "y"),
              std::string("attribute y not allowed on <x>"));
    EXPECT_EQ(vermilion::xml_missing_reason("name"), std::string("<name> missing"));
    EXPECT_EQ(vermilion::xml_attribute_missing_reason("project", "format"),
              std::string("attribute format missing on <project>"));
    EXPECT_EQ(vermilion::xml_too_many_reason("folder", 50),
              std::string("too many <folder> (over 50)"));
    EXPECT_EQ(vermilion::xml_too_many_reason("tab", 1000),
              std::string("too many <tab> (over 1,000)"));
    EXPECT_EQ(vermilion::xml_text_not_allowed_reason("project"),
              std::string("text not allowed in <project>"));
}

TEST(XmlMessages, TheValueReasons) {
    const std::string subject = vermilion::xml_value_subject("name");
    EXPECT_EQ(vermilion::xml_too_long_reason(subject, 100),
              std::string("value of <name> too long (over 100 characters)"));
    EXPECT_EQ(vermilion::xml_too_long_reason(subject, 4096),
              std::string("value of <name> too long (over 4,096 characters)"));
    EXPECT_EQ(vermilion::xml_too_long_reason(subject, 1),
              std::string("value of <name> too long (over 1 character)"));
    EXPECT_EQ(vermilion::xml_character_not_allowed_reason(subject),
              std::string("value of <name> has a character not allowed"));
    EXPECT_EQ(vermilion::xml_not_relative_path_reason(vermilion::xml_value_subject("folder")),
              std::string("value of <folder> not a relative path inside the project"));
}

TEST(XmlMessages, TheWritersReasons) {
    const std::string subject = vermilion::xml_text_subject("name");
    EXPECT_EQ(vermilion::xml_not_utf8_reason(subject),
              std::string("text of <name> not valid UTF-8"));
    EXPECT_EQ(vermilion::xml_cannot_hold_reason(subject),
              std::string("text of <name> has a character XML cannot hold"));
    EXPECT_EQ(vermilion::xml_cannot_hold_reason(vermilion::xml_value_subject("a", "b")),
              std::string("value of attribute b on <a> has a character XML cannot hold"));
    EXPECT_EQ(vermilion::xml_cannot_write_reason("project"),
              std::string("<project> cannot be written as XML"));
}

TEST(XmlMessages, NamesInReasonsAreCut) {
    const std::string long_name(41, 'n');
    const std::string shown = std::string(40, 'n') + kEllipsis;
    EXPECT_EQ(vermilion::xml_not_allowed_reason(long_name), "<" + shown + "> not allowed here");
    EXPECT_EQ(vermilion::xml_attribute_not_allowed_reason(long_name, long_name),
              "attribute " + shown + " not allowed on <" + shown + ">");
    EXPECT_EQ(vermilion::xml_missing_reason("\x1b[31m"), "<" + kEllipsis + "> missing");
    EXPECT_EQ(vermilion::xml_value_subject("a", long_name),
              "value of attribute " + shown + " on <a>");
    EXPECT_EQ(vermilion::xml_attribute_missing_reason("a\x01", "b\xff"),
              "attribute b" + kEllipsis + " missing on <a" + kEllipsis + ">");
    EXPECT_EQ(vermilion::xml_too_many_reason(long_name, 2), "too many <" + shown + "> (over 2)");
    EXPECT_EQ(vermilion::xml_text_not_allowed_reason(long_name),
              "text not allowed in <" + shown + ">");
    EXPECT_EQ(vermilion::xml_text_subject(long_name), "text of <" + shown + ">");
    EXPECT_EQ(vermilion::xml_cannot_write_reason(long_name),
              "<" + shown + "> cannot be written as XML");
}

} // namespace
