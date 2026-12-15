// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the XML reader's refusals: malformed and hostile files, the encodings, DOCTYPE, the
// limits on size, depth and nodes, and reading a file from disk.

#include <gtest/gtest.h>

#include <glib.h>

#include <filesystem>
#include <fstream>
#include <string>

#include "core/result.h"
#include "project/xml_reader.h"
#include "project/xml_tree.h"

namespace {

namespace fs = std::filesystem;

using vermilion::Result;
using vermilion::XmlDocument;
using vermilion::XmlLimits;

const XmlLimits kRoomy{1024 * 1024, 32, 50000};

// The message `text` is refused with, read with `limits`; empty when it is read.
std::string refusal(const std::string& text, const XmlLimits& limits = kRoomy) {
    const Result<XmlDocument> got = vermilion::read_xml(text, "p.vpf", limits);
    return got.is_ok() ? std::string() : got.error().message;
}

// `count` elements nested in each other: <e><e>...</e></e>.
std::string nested(int count) {
    std::string text;
    for (int i = 0; i < count; ++i) {
        text += "<e>";
    }
    for (int i = 0; i < count; ++i) {
        text += "</e>";
    }
    return text;
}

TEST(XmlReaderRefusals, MalformedXmlGivesExpatsReasonAndPlace) {
    EXPECT_EQ(refusal("<a>\n  <b></c>\n</a>"),
              std::string("Could not read p.vpf: line 2, column 8: mismatched tag"));
    EXPECT_EQ(refusal(""), std::string("Could not read p.vpf: line 1, column 1: no element found"));
    EXPECT_EQ(refusal("<a>&nope;</a>"),
              std::string("Could not read p.vpf: line 1, column 4: undefined entity"));
    EXPECT_EQ(refusal("<a/><b/>"),
              std::string("Could not read p.vpf: line 1, column 5: junk after document element"));
    EXPECT_EQ(refusal("<a x=\"1\" x=\"2\"/>"),
              std::string("Could not read p.vpf: line 1, column 10: duplicate attribute"));
}

TEST(XmlReaderRefusals, CharactersXmlCannotHoldAreRefused) {
    const std::string invalid =
        "Could not read p.vpf: line 1, column 4: not well-formed (invalid token)";
    EXPECT_EQ(refusal("<a>\x01</a>"), invalid);
    EXPECT_EQ(refusal(std::string("<a>\0</a>", 8)), invalid);
    EXPECT_EQ(refusal("<a>\xef\xbf\xbe</a>"), invalid); // U+FFFE
    EXPECT_EQ(refusal("<a>\xff</a>"), invalid);         // not UTF-8
    EXPECT_EQ(refusal("<a>\xc3</a>"), invalid);         // a character cut short
}

TEST(XmlReaderRefusals, AnUnresolvedMergeIsMalformed) {
    const std::string merge = "<project>\n<<<<<<< HEAD\n  <name>A</name>\n=======\n"
                              "  <name>B</name>\n>>>>>>> theirs\n</project>\n";
    EXPECT_EQ(
        refusal(merge),
        std::string("Could not read p.vpf: line 2, column 2: not well-formed (invalid token)"));
}

TEST(XmlReaderRefusals, ADoctypeIsRefusedWithItsPlace) {
    EXPECT_EQ(refusal("<?xml version=\"1.0\"?>\n<!DOCTYPE a [<!ENTITY x \"y\">]>\n<a>&x;</a>"),
              std::string("Could not read p.vpf: line 2, column 13: DOCTYPE not allowed"));
    EXPECT_EQ(refusal("<!DOCTYPE a SYSTEM \"file:///etc/passwd\"><a/>"),
              std::string("Could not read p.vpf: line 1, column 40: DOCTYPE not allowed"));
}

TEST(XmlReaderRefusals, BillionLaughsNeverStarts) {
    std::string text = "<!DOCTYPE l [<!ENTITY l0 \"ha\">";
    for (int i = 1; i < 10; ++i) {
        const std::string prev = "&l" + std::to_string(i - 1) + ";";
        std::string value;
        for (int j = 0; j < 10; ++j) {
            value += prev;
        }
        text += "<!ENTITY l" + std::to_string(i) + " \"" + value + "\">";
    }
    text += "]><l>&l9;</l>";
    EXPECT_EQ(refusal(text),
              std::string("Could not read p.vpf: line 1, column 13: DOCTYPE not allowed"));
}

TEST(XmlReaderRefusals, EncodingsOtherThanUtf8AreRefused) {
    const std::string declared = "Could not read p.vpf: line 1, column 1: encoding not UTF-8";
    EXPECT_EQ(refusal("<?xml version=\"1.0\" encoding=\"ISO-8859-1\"?><a/>"), declared);
    EXPECT_EQ(refusal("<?xml version=\"1.0\" encoding=\"UTF-16\"?><a/>"), declared);
    EXPECT_EQ(refusal("<?xml version=\"1.0\" encoding=\"UTF8\"?><a/>"), declared);
    EXPECT_EQ(
        refusal("<?xml version=\"1.0\" encoding=\"UTF-8 \"?><a/>"),
        std::string("Could not read p.vpf: line 1, column 36: XML declaration not well-formed"));
}

TEST(XmlReaderRefusals, Utf16ByteOrderMarksAreRefusedWithoutAPlace) {
    const std::string refused = "Could not read p.vpf: encoding not UTF-8";
    EXPECT_EQ(refusal(std::string("\xff\xfe<\0a\0/\0>\0", 10)), refused);
    EXPECT_EQ(refusal(std::string("\xfe\xff\0<\0a\0/\0>", 10)), refused);
    EXPECT_EQ(refusal(std::string("\xff\xfe\0\0<\0\0\0", 8)), refused); // UTF-32, little-endian
}

TEST(XmlReaderRefusals, TheSizeLimitIsCheckedFirst) {
    const XmlLimits limits{64, 32, 50000};
    const std::string at_limit = "<a>" + std::string(57, 'x') + "</a>";
    ASSERT_EQ(at_limit.size(), 64u);
    EXPECT_EQ(refusal(at_limit, limits), std::string());
    EXPECT_EQ(refusal(at_limit + "\n", limits),
              std::string("Could not read p.vpf: file too large (over 64 bytes)"));
    // Over the limit and malformed: the size is what is reported.
    EXPECT_EQ(refusal(std::string(65, '<'), limits),
              std::string("Could not read p.vpf: file too large (over 64 bytes)"));
    // A byte-order mark counts towards the size.
    EXPECT_EQ(refusal("\xef\xbb\xbf" + at_limit, limits),
              std::string("Could not read p.vpf: file too large (over 64 bytes)"));
}

TEST(XmlReaderRefusals, TheDepthLimitStopsAtTheElementTooDeep) {
    const XmlLimits limits{1024 * 1024, 16, 50000};
    EXPECT_EQ(refusal(nested(16), limits), std::string());
    EXPECT_EQ(refusal(nested(17), limits),
              std::string("Could not read p.vpf: line 1, column 49: nested too deeply (over 16 "
                          "levels)"));
    // Deep nesting far past the limit stops at the first element too deep.
    EXPECT_EQ(refusal(nested(100000), XmlLimits{4 * 1024 * 1024, 32, 50000}),
              std::string("Could not read p.vpf: line 1, column 97: nested too deeply (over 32 "
                          "levels)"));
}

TEST(XmlReaderRefusals, EveryKindOfNodeCounts) {
    // a, x, b, the text, the comment and the instruction: six nodes.
    const std::string six = "<a x=\"1\"><b/>t<!--c--><?p d?></a>";
    EXPECT_EQ(refusal(six, XmlLimits{1024, 32, 6}), std::string());
    EXPECT_EQ(refusal(six, XmlLimits{1024, 32, 5}),
              std::string("Could not read p.vpf: line 1, column 23: too many nodes (over 5)"));
    EXPECT_EQ(refusal(six, XmlLimits{1024, 32, 1}),
              std::string("Could not read p.vpf: line 1, column 1: too many nodes (over 1)"));
}

TEST(XmlReaderRefusals, ARunOfTextIsOneNodeAndLayoutCounts) {
    EXPECT_EQ(refusal("<a>x &amp; y<![CDATA[z]]>&#65;</a>", XmlLimits{1024, 32, 2}), std::string());
    // a, the line break, b, the line break: four nodes, though the tree keeps two.
    EXPECT_EQ(refusal("<a>\n<b/>\n</a>", XmlLimits{1024, 32, 4}), std::string());
    EXPECT_EQ(refusal("<a>\n<b/>\n</a>", XmlLimits{1024, 32, 3}),
              std::string("Could not read p.vpf: line 2, column 5: too many nodes (over 3)"));
}

TEST(XmlReaderRefusals, NodesBeforeAndAfterTheRootCount) {
    EXPECT_EQ(refusal("<!--1--><?p?><a/><!--2-->", XmlLimits{1024, 32, 4}), std::string());
    EXPECT_EQ(refusal("<!--1--><?p?><a/><!--2-->", XmlLimits{1024, 32, 3}),
              std::string("Could not read p.vpf: line 1, column 18: too many nodes (over 3)"));
}

TEST(XmlReaderRefusals, ManyAttributesCountOneByOne) {
    std::string text = "<a";
    for (int i = 0; i < 20000; ++i) {
        text += " a" + std::to_string(i) + "=\"\"";
    }
    text += "/>";
    EXPECT_EQ(refusal(text, XmlLimits{1024 * 1024, 32, 10000}),
              std::string("Could not read p.vpf: line 1, column 1: too many nodes (over 10,000)"));
}

class XmlReaderFileTest : public ::testing::Test {
protected:
    void SetUp() override {
        g_autofree char* made = g_dir_make_tmp("vermilion-xml-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        folder_ = made;
        path_ = folder_ + "/project.vpf";
    }

    void TearDown() override {
        std::error_code ec;
        fs::remove_all(folder_, ec);
    }

    void put(const std::string& text) {
        std::ofstream out(path_, std::ios::binary);
        out << text;
    }

    std::string folder_;
    std::string path_;
};

TEST_F(XmlReaderFileTest, AFileIsReadFromDisk) {
    put("<project><name>W</name></project>\n");
    const Result<XmlDocument> got = vermilion::read_xml_file(path_, kRoomy);
    ASSERT_TRUE(got.is_ok()) << got.error().message;
    EXPECT_EQ(got.value().root.name, std::string("project"));
    EXPECT_EQ(vermilion::xml_text_of(got.value().root.children[0]), std::string("W"));
}

TEST_F(XmlReaderFileTest, AFileOverTheLimitIsRefusedBeforeItIsRead) {
    put("<a>" + std::string(300, 'x') + "</a>");
    const Result<XmlDocument> got = vermilion::read_xml_file(path_, XmlLimits{307, 32, 50000});
    EXPECT_TRUE(got.is_ok());
    const Result<XmlDocument> over = vermilion::read_xml_file(path_, XmlLimits{306, 32, 50000});
    ASSERT_FALSE(over.is_ok());
    EXPECT_EQ(over.error().message,
              "Could not read " + path_ + ": file too large (over 306 bytes)");
}

TEST_F(XmlReaderFileTest, AMalformedFileNamesItsPath) {
    put("<a>\n</b>");
    const Result<XmlDocument> got = vermilion::read_xml_file(path_, kRoomy);
    ASSERT_FALSE(got.is_ok());
    EXPECT_EQ(got.error().message,
              "Could not read " + path_ + ": line 2, column 3: mismatched tag");
}

TEST_F(XmlReaderFileTest, AMissingFileOrAFolderIsRefused) {
    const Result<XmlDocument> missing = vermilion::read_xml_file(path_, kRoomy);
    ASSERT_FALSE(missing.is_ok());
    EXPECT_EQ(missing.error().message, "Could not read " + path_ + ": No such file or directory");
    fs::create_directory(path_);
    const Result<XmlDocument> folder = vermilion::read_xml_file(path_, kRoomy);
    ASSERT_FALSE(folder.is_ok());
    EXPECT_EQ(folder.error().message, "Could not read " + path_ + ": Is a directory");
}

} // namespace
