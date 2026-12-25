// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of one side of a comparison: the limits in their order, the decoding of a file and the
// line endings made LF, for a file and for the text of a document.

#include "core/diff_source.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>

namespace {

using vermilion::DiffSide;
using vermilion::kDiffMaxBytes;
using vermilion::kDiffMaxLines;
using vermilion::LineEnding;
using vermilion::SideProblem;
using vermilion::TextEncoding;
using vermilion::TextFormat;

constexpr std::uint64_t kLimit = 350000;

DiffSide file(const std::string& bytes, std::uint64_t limit = kLimit) {
    return vermilion::side_from_file(bytes, limit);
}

DiffSide text(const std::string& utf8, std::uint64_t limit = kLimit) {
    return vermilion::side_from_text(utf8, TextFormat{}, false, limit);
}

// `count` lines, each `line` (its line ending included).
std::string repeated(const std::string& line, std::size_t count) {
    std::string out;
    out.reserve(line.size() * count);
    for (std::size_t i = 0; i < count; ++i) {
        out += line;
    }
    return out;
}

TEST(DiffSource, AnEmptyFileIsAnEmptyText) {
    const DiffSide side = file("");
    EXPECT_EQ(side.problem, SideProblem::None);
    EXPECT_EQ(side.text, "");
    EXPECT_EQ(side.lines, std::size_t{0});
    EXPECT_EQ(side.size, std::uint64_t{0});
    EXPECT_EQ(side.format.encoding, TextEncoding::Utf8);
    EXPECT_FALSE(side.format.bom);
}

TEST(DiffSource, AUtf8FileKeepsItsTextAndItsLineEndingsBecomeLf) {
    const DiffSide side = file("one\r\ntwo\r\nthree");
    EXPECT_EQ(side.problem, SideProblem::None);
    EXPECT_EQ(side.text, "one\ntwo\nthree");
    EXPECT_EQ(side.format.line_ending, LineEnding::CrLf);
    EXPECT_FALSE(side.mixed_line_endings);
    EXPECT_EQ(side.lines, std::size_t{3});
    EXPECT_EQ(side.size, std::uint64_t{15});
    EXPECT_EQ(side.longest_line, std::uint64_t{5});
}

TEST(DiffSource, MixedLineEndingsAllBecomeLfAndTheMajorityIsNamed) {
    const DiffSide side = file("a\nb\r\nc\rd\r");
    EXPECT_EQ(side.text, "a\nb\nc\nd\n");
    EXPECT_TRUE(side.mixed_line_endings);
    EXPECT_EQ(side.format.line_ending, LineEnding::Cr); // one LF, one CR LF, two lone CRs
    EXPECT_EQ(side.lines, std::size_t{4});
}

TEST(DiffSource, AByteOrderMarkStaysAtTheStartAsUFeff) {
    const DiffSide side = file("\xEF\xBB\xBF"
                               "x\n");
    EXPECT_EQ(side.problem, SideProblem::None);
    EXPECT_EQ(side.text, "\xEF\xBB\xBF"
                         "x\n");
    EXPECT_EQ(side.format.encoding, TextEncoding::Utf8);
    EXPECT_TRUE(side.format.bom);
}

TEST(DiffSource, Utf16IsDecodedAndItsByteOrderMarkStays) {
    const DiffSide le = file(std::string("\xFF\xFE"
                                         "a\0\r\0\n\0\xE9\0",
                                         10));
    EXPECT_EQ(le.problem, SideProblem::None);
    EXPECT_EQ(le.format.encoding, TextEncoding::Utf16Le);
    EXPECT_EQ(le.text, "\xEF\xBB\xBF"
                       "a\n\xC3\xA9");
    EXPECT_EQ(le.lines, std::size_t{2});
    const DiffSide be = file(std::string("\xFE\xFF\0a\0\n", 6));
    EXPECT_EQ(be.format.encoding, TextEncoding::Utf16Be);
    EXPECT_EQ(be.text, "\xEF\xBB\xBF"
                       "a\n");
}

TEST(DiffSource, Windows1252AndLatin1AreDecoded) {
    const DiffSide windows = file("caf\xE9 \x80\n");
    EXPECT_EQ(windows.format.encoding, TextEncoding::Windows1252);
    EXPECT_EQ(windows.text, "caf\xC3\xA9 \xE2\x82\xAC\n");
    const DiffSide latin = file("a\x81");
    EXPECT_EQ(latin.format.encoding, TextEncoding::Latin1);
    EXPECT_EQ(latin.text, "a\xC2\x81");
}

// The byte-order mark says UTF-8, so the scanner asks no further; a text buffer would refuse the
// text, and a merge would lose the lines it was to put in.
TEST(DiffSource, InvalidBytesAfterAByteOrderMarkCannotBeDecoded) {
    const DiffSide side = file("\xEF\xBB\xBFone\ntw\xFFo\n");
    EXPECT_EQ(side.problem, SideProblem::CannotDecode);
    EXPECT_EQ(side.format.encoding, TextEncoding::Utf8);
    EXPECT_TRUE(side.text.empty());
    EXPECT_EQ(file("\xEF\xBB\xBFone\n").problem, SideProblem::None);
}

TEST(DiffSource, ALoneSurrogateCannotBeDecoded) {
    const DiffSide side = file(std::string("\xFF\xFE\x00\xD8"
                                           "a\0",
                                           6));
    EXPECT_EQ(side.problem, SideProblem::CannotDecode);
    EXPECT_EQ(side.format.encoding, TextEncoding::Utf16Le);
    EXPECT_TRUE(side.text.empty());
}

TEST(DiffSource, TooLargeComesFirstAndTheLimitItselfIsAllowed) {
    std::string bytes(kDiffMaxBytes, 'a');
    DiffSide side = file(bytes, kDiffMaxBytes);
    EXPECT_EQ(side.problem, SideProblem::None);
    EXPECT_EQ(side.lines, std::size_t{1});
    bytes += '\0';
    side = file(bytes, 1);
    EXPECT_EQ(side.problem, SideProblem::TooLarge);
    EXPECT_EQ(side.size, kDiffMaxBytes + 1);
    EXPECT_EQ(side.longest_line, std::uint64_t{0}); // nothing else is looked at
    EXPECT_TRUE(side.text.empty());
}

TEST(DiffSource, ABinaryFileIsFoundBeforeALongLine) {
    EXPECT_EQ(file(std::string("abcdefgh\0", 9), 3).problem, SideProblem::Binary);
    EXPECT_EQ(file(std::string("\xFF\xFE"
                               "a",
                               3))
                  .problem,
              SideProblem::Binary); // UTF-16 with an odd number of bytes
}

TEST(DiffSource, ALineIsLongWhenItHasMoreCharactersThanTheLimit) {
    DiffSide side = file("ab\n\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\n", 5);
    EXPECT_EQ(side.problem, SideProblem::None); // five characters in ten bytes
    side = file("ab\nabcdef\n", 5);
    EXPECT_EQ(side.problem, SideProblem::LongLine);
    EXPECT_EQ(side.longest_line, std::uint64_t{6});
    EXPECT_TRUE(side.text.empty());
}

TEST(DiffSource, ALongLineIsFoundBeforeTheDecoding) {
    const DiffSide side = file(std::string("\xFF\xFE\x00\xD8"
                                           "a\0b\0",
                                           8),
                               1);
    EXPECT_EQ(side.problem, SideProblem::LongLine);
    EXPECT_EQ(side.longest_line, std::uint64_t{3});
}

TEST(DiffSource, MoreThanAMillionLinesAreTooMany) {
    std::string bytes = repeated("x\n", kDiffMaxLines);
    DiffSide side = file(bytes);
    EXPECT_EQ(side.problem, SideProblem::None);
    EXPECT_EQ(side.lines, kDiffMaxLines);
    bytes += "x"; // a last line without a line ending still counts
    side = file(bytes);
    EXPECT_EQ(side.problem, SideProblem::TooManyLines);
    EXPECT_EQ(side.lines, kDiffMaxLines + 1);
    EXPECT_TRUE(side.text.empty());
}

TEST(DiffSource, TheDecodingComesBeforeTheLineCount) {
    const std::string bytes = "\xFF\xFE" + repeated(std::string("x\0\n\0", 4), kDiffMaxLines + 1) +
                              std::string("\x00\xD8", 2);
    EXPECT_EQ(file(bytes).problem, SideProblem::CannotDecode);
}

TEST(DiffSource, TheTextOfADocumentKeepsItsFormatAndItsLineEndingsBecomeLf) {
    TextFormat format;
    format.encoding = TextEncoding::Windows1252;
    format.line_ending = LineEnding::CrLf;
    const DiffSide side = vermilion::side_from_text("caf\xC3\xA9\r\nx\ry", format, true, kLimit);
    EXPECT_EQ(side.problem, SideProblem::None);
    EXPECT_EQ(side.text, "caf\xC3\xA9\nx\ny");
    EXPECT_EQ(side.format.encoding, TextEncoding::Windows1252);
    EXPECT_EQ(side.format.line_ending, LineEnding::CrLf);
    EXPECT_TRUE(side.mixed_line_endings);
    EXPECT_EQ(side.lines, std::size_t{3});
    EXPECT_EQ(side.longest_line, std::uint64_t{4});
    EXPECT_EQ(side.size, std::uint64_t{10});
}

TEST(DiffSource, TheTextOfADocumentCountsCodePointsBetweenLineEndings) {
    EXPECT_EQ(text("\xC3\xA9\xC3\xA9\xC3\xA9", 3).problem, SideProblem::None);
    EXPECT_EQ(text("abc\rabcd", 3).problem, SideProblem::LongLine);
    EXPECT_EQ(text("abc\r\nabc\rabc", 3).problem, SideProblem::None);
    const DiffSide side = text("ab\nabcdef", 5);
    EXPECT_EQ(side.problem, SideProblem::LongLine);
    EXPECT_EQ(side.longest_line, std::uint64_t{6});
    EXPECT_TRUE(side.text.empty());
}

TEST(DiffSource, TheTextOfADocumentHasTheSizeAndLineLimitsButNoBinaryCheck) {
    DiffSide side = text(std::string(kDiffMaxBytes + 1, 'a'), 1);
    EXPECT_EQ(side.problem, SideProblem::TooLarge);
    EXPECT_EQ(side.size, kDiffMaxBytes + 1);
    side = text(std::string("a\0b", 3));
    EXPECT_EQ(side.problem, SideProblem::None);
    EXPECT_EQ(side.text, std::string("a\0b", 3));
    side = text(repeated("x\r\n", kDiffMaxLines));
    EXPECT_EQ(side.problem, SideProblem::None);
    EXPECT_EQ(side.lines, kDiffMaxLines);
    side = text(repeated("x\r\n", kDiffMaxLines) + "x");
    EXPECT_EQ(side.problem, SideProblem::TooManyLines);
    EXPECT_EQ(side.lines, kDiffMaxLines + 1);
}

} // namespace
