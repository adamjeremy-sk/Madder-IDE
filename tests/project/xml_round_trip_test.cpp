// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the round trip of the project files' XML: read, write, read again. A file Vermilion
// wrote comes back byte for byte; a file laid out elsewhere keeps its content and takes
// Vermilion's layout.

#include <gtest/gtest.h>

#include <string>

#include "core/result.h"
#include "project/xml_reader.h"
#include "project/xml_tree.h"
#include "project/xml_writer.h"

namespace {

using vermilion::Result;
using vermilion::XmlDocument;
using vermilion::XmlLimits;

const XmlLimits kRoomy{1024 * 1024, 32, 50000};
const std::string kDeclaration = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";

XmlDocument read(const std::string& text) {
    Result<XmlDocument> got = vermilion::read_xml(text, "test.vpf", kRoomy);
    EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
    return got.is_ok() ? std::move(got).value() : XmlDocument{};
}

std::string write(const XmlDocument& doc) {
    const Result<std::string> got = vermilion::write_xml(doc);
    EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
    return got.is_ok() ? got.value() : std::string();
}

// Files in Vermilion's layout: each reads and writes back byte for byte.
const char* const kOurs[] = {
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<a/>\n",
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!-- Vermilion project -->\n"
    "<project format=\"1\">\n"
    "  <name>WeatherAPP</name>\n"
    "  <!-- the build, from M4 -->\n"
    "  <build>\n"
    "    <command>cmake --build build &amp;&amp; ctest</command>\n"
    "    <future x=\"1\" y=\"a &quot;b&quot;\"/>\n"
    "  </build>\n"
    "  <?vermilion keep?>\n"
    "</project>\n"
    "<!-- end -->\n",
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<doc>\n"
    "  <p>\n  Some <b>bold</b> and <i><x/></i>\n</p>\n"
    "  <t> </t>\n"
    "  <v a=\"&#9;&#10;&#13;\">line&#13;\n2</v>\n"
    "</doc>\n",
};

TEST(XmlRoundTrip, AFileVermilionWroteComesBackByteForByte) {
    for (const char* text : kOurs) {
        EXPECT_EQ(write(read(text)), std::string(text));
    }
}

TEST(XmlRoundTrip, AFileLaidOutElsewhereKeepsItsContentInOurLayout) {
    const std::string theirs = "<?xml version='1.0'?>\r\n"
                               "<project   format='1'>\r\n"
                               "\t<name>WeatherAPP</name>\r\n"
                               "\t<!-- kept -->\r\n"
                               "\t<build><command>make</command></build>\r\n"
                               "\t<empty></empty>\r\n"
                               "</project>";
    const XmlDocument doc = read(theirs);
    const std::string ours = write(doc);
    EXPECT_EQ(ours, kDeclaration + "<project format=\"1\">\n"
                                   "  <name>WeatherAPP</name>\n"
                                   "  <!-- kept -->\n"
                                   "  <build>\n"
                                   "    <command>make</command>\n"
                                   "  </build>\n"
                                   "  <empty/>\n"
                                   "</project>\n");
    EXPECT_TRUE(vermilion::xml_same(read(ours), doc));
    EXPECT_EQ(write(read(ours)), ours);
}

TEST(XmlRoundTrip, CdataComesBackAsEscapedText) {
    const XmlDocument doc = read("<a><![CDATA[x < y && z]]></a>");
    EXPECT_EQ(write(doc), kDeclaration + "<a>x &lt; y &amp;&amp; z</a>\n");
}

TEST(XmlRoundTrip, AByteOrderMarkIsDroppedAtTheSave) {
    EXPECT_EQ(write(read("\xef\xbb\xbf<a/>")), kDeclaration + "<a/>\n");
}

TEST(XmlRoundTrip, TheDeclarationIsAlwaysOurs) {
    EXPECT_EQ(write(read("<?xml version=\"1.0\" encoding=\"us-ascii\" standalone=\"yes\"?><a/>")),
              kDeclaration + "<a/>\n");
    EXPECT_EQ(write(read("<a/>")), kDeclaration + "<a/>\n");
}

TEST(XmlRoundTrip, ValuesWithLineBreaksAndTabsSurvive) {
    const XmlDocument doc = read("<a v=\"x&#10;y&#9;z&#13;\">p&#13;q</a>");
    const XmlDocument again = read(write(doc));
    EXPECT_TRUE(vermilion::xml_same(again, doc));
    EXPECT_EQ(again.root.attributes[0].value, std::string("x\ny\tz\r"));
    EXPECT_EQ(vermilion::xml_text_of(again.root), std::string("p\rq"));
}

TEST(XmlRoundTrip, MixedTextSurvivesEveryPiece) {
    const std::string text = "<p>  a <b>\n  <c/>\n</b> b <!--n--> c  </p>";
    const XmlDocument doc = read(text);
    const XmlDocument again = read(write(doc));
    EXPECT_TRUE(vermilion::xml_same(again, doc));
    EXPECT_EQ(write(again), kDeclaration + "<p>  a <b><c/></b> b <!--n--> c  </p>\n");
}

TEST(XmlRoundTrip, AFileOfEveryKindOfNodeSurvivesTwice) {
    const std::string text = "<!--a--><?p q?><r x=\"&lt;&amp;&gt;&quot;'\">"
                             "<s>\xc3\xa9\xf0\x9f\x98\x80</s><t/><u>1<v/>2</u><!--w--></r><?z?>";
    const XmlDocument first = read(text);
    const std::string once = write(first);
    const XmlDocument second = read(once);
    EXPECT_TRUE(vermilion::xml_same(second, first));
    EXPECT_EQ(write(second), once);
}

} // namespace
