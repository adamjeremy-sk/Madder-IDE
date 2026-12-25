// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for with_line_ending and check_saved_file: a file read back after a save (F1).

#include <gtest/gtest.h>

#include <fcntl.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "core/file_hash.h"
#include "core/saved_check.h"
#include "core/text_format.h"

namespace {

using vermilion::check_saved_file;
using vermilion::LineEnding;
using vermilion::SavedCheck;
using vermilion::TextEncoding;
using vermilion::TextFormat;
using vermilion::with_line_ending;

// A test that would hang on a FIFO ends the test program instead: SIGALRM's default action.
constexpr unsigned kHangSeconds = 10;

TextFormat format_of(TextEncoding encoding, LineEnding ending) {
    TextFormat format;
    format.encoding = encoding;
    format.line_ending = ending;
    return format;
}

class SavedCheckTest : public ::testing::Test {
protected:
    void SetUp() override {
        g_autofree char* made = g_dir_make_tmp("vermilion-saved-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        folder_ = made;
    }

    void TearDown() override {
        for (const std::string& name : names_) {
            g_unlink((folder_ + "/" + name).c_str());
        }
        g_rmdir(folder_.c_str());
    }

    // The path of `name` in the test's folder, removed again after the test.
    std::string path(const std::string& name) {
        names_.push_back(name);
        return folder_ + "/" + name;
    }

    std::string write_file(const std::string& name, const std::string& bytes) {
        const std::string p = path(name);
        std::ofstream(p, std::ios::binary) << bytes;
        return p;
    }

    std::string folder_;
    std::vector<std::string> names_;
};

TEST(SavedCheckLineEnding, EveryLineEndBecomesTheFormats) {
    const std::string text = "a\nb\r\nc\rd";
    EXPECT_EQ(with_line_ending(text, LineEnding::Lf), "a\nb\nc\nd");
    EXPECT_EQ(with_line_ending(text, LineEnding::CrLf), "a\r\nb\r\nc\r\nd");
    EXPECT_EQ(with_line_ending(text, LineEnding::Cr), "a\rb\rc\rd");
}

TEST(SavedCheckLineEnding, ALoneCrBeforeACrLfIsTwoLineEnds) {
    EXPECT_EQ(with_line_ending("a\r\r\nb\r", LineEnding::Lf), "a\n\nb\n");
}

TEST(SavedCheckLineEnding, TextWithoutLineEndsStaysAsItIs) {
    EXPECT_EQ(with_line_ending("", LineEnding::CrLf), "");
    EXPECT_EQ(with_line_ending("caf\xC3\xA9 \xE2\x80\xA8 x", LineEnding::CrLf),
              "caf\xC3\xA9 \xE2\x80\xA8 x");
}

// The file holds what the save wrote: the same, with the stamp of its bytes. 1797033600 is
// 2026-12-12 00:00:00 UTC.
TEST_F(SavedCheckTest, TheSavedTextWithItsLineEndsIsTheSame) {
    const std::string bytes = "one\r\ntwo\r\n";
    const std::string p = write_file("crlf.txt", bytes);
    const struct timespec times[2] = {{1797033600, 0}, {1797033600, 123456789}};
    ASSERT_EQ(utimensat(AT_FDCWD, p.c_str(), times, 0), 0);
    const SavedCheck check =
        check_saved_file(p, "one\ntwo\n", format_of(TextEncoding::Utf8, LineEnding::CrLf));
    EXPECT_TRUE(check.readable);
    EXPECT_TRUE(check.same);
    EXPECT_EQ(check.stamp.mtime_us, std::int64_t{1797033600123456});
    EXPECT_EQ(check.stamp.size, bytes.size());
    EXPECT_EQ(check.stamp.hash, vermilion::hash_bytes(bytes.data(), bytes.size()));
    EXPECT_FALSE(check.stamp.time_only);
}

TEST_F(SavedCheckTest, BytesInAnotherEncodingAreDecodedFirst) {
    const std::string p = write_file("latin.txt", "caf\xE9\n");
    EXPECT_TRUE(
        check_saved_file(p, "caf\xC3\xA9\n", format_of(TextEncoding::Latin1, LineEnding::Lf)).same);
}

// The byte-order mark is part of the text (U+FEFF) and of the bytes.
TEST_F(SavedCheckTest, Utf16WithAByteOrderMarkIsTheSame) {
    const std::string p = write_file("utf16.txt", std::string("\xFF\xFE"
                                                              "x\0\n\0",
                                                              6));
    EXPECT_TRUE(check_saved_file(p,
                                 "\xEF\xBB\xBF"
                                 "x\n",
                                 format_of(TextEncoding::Utf16Le, LineEnding::Lf))
                    .same);
}

// Something wrote over the saved file: not the same, and the stamp is that of what is there now.
TEST_F(SavedCheckTest, OneOtherByteIsNotTheSame) {
    const std::string bytes = "one\ntwX\n";
    const std::string p = write_file("other.txt", bytes);
    const SavedCheck check =
        check_saved_file(p, "one\ntwo\n", format_of(TextEncoding::Utf8, LineEnding::Lf));
    EXPECT_TRUE(check.readable);
    EXPECT_FALSE(check.same);
    EXPECT_EQ(check.stamp.size, bytes.size());
    EXPECT_EQ(check.stamp.hash, vermilion::hash_bytes(bytes.data(), bytes.size()));
}

// A save that stopped half way leaves the beginning of what it wrote, also half a character.
TEST_F(SavedCheckTest, TheBeginningOfTheTextIsCutOff) {
    const std::string text = "one\nh\xc3\xb6he\nthree\n";
    const TextFormat utf8 = format_of(TextEncoding::Utf8, LineEnding::CrLf);
    const TextFormat utf16 = format_of(TextEncoding::Utf16Le, LineEnding::Lf);
    const std::string wide("o\0n\0e\0\n\0h\0\xf6", 11);
    for (const std::string& bytes : {std::string(), std::string("one\r\nh\xc3")}) {
        const SavedCheck check = check_saved_file(write_file("cut.txt", bytes), text, utf8);
        EXPECT_TRUE(check.readable);
        EXPECT_FALSE(check.same);
        EXPECT_TRUE(check.cut_off) << bytes.size();
    }
    EXPECT_TRUE(check_saved_file(write_file("wide.txt", wide), text, utf16).cut_off);
    const std::string whole = "one\r\nh\xc3\xb6he\r\nthree\r\n";
    EXPECT_FALSE(check_saved_file(write_file("whole.txt", whole), text, utf8).cut_off);
    for (const std::string& bytes :
         {std::string("theirs\r\n"), std::string("one\r\ntheirs\r\n"), whole + "more\r\n"}) {
        EXPECT_FALSE(check_saved_file(write_file("other.txt", bytes), text, utf8).cut_off) << bytes;
        EXPECT_FALSE(check_saved_file(write_file("other.txt", bytes), text, utf16).cut_off);
    }
}

TEST_F(SavedCheckTest, OtherLineEndsAreNotTheSame) {
    const std::string p = write_file("ends.txt", "one\ntwo\n");
    EXPECT_FALSE(
        check_saved_file(p, "one\ntwo\n", format_of(TextEncoding::Utf8, LineEnding::CrLf)).same);
}

TEST_F(SavedCheckTest, BytesThatCannotBeDecodedAreNotTheSame) {
    const std::string p = write_file("broken.txt", "a\xFF\n");
    const SavedCheck check =
        check_saved_file(p, "a\xFF\n", format_of(TextEncoding::Utf8, LineEnding::Lf));
    EXPECT_TRUE(check.readable);
    EXPECT_FALSE(check.same);
}

TEST_F(SavedCheckTest, AMissingFileCannotBeRead) {
    const SavedCheck check = check_saved_file(path("missing.txt"), "text\n",
                                              format_of(TextEncoding::Utf8, LineEnding::Lf));
    EXPECT_FALSE(check.readable);
    EXPECT_FALSE(check.same);
}

// A FIFO put in the file's place is refused at once, without waiting for a writer.
TEST_F(SavedCheckTest, AFifoCannotBeRead) {
    const std::string p = path("pipe");
    ASSERT_EQ(mkfifo(p.c_str(), 0600), 0);
    alarm(kHangSeconds);
    const SavedCheck check =
        check_saved_file(p, "text\n", format_of(TextEncoding::Utf8, LineEnding::Lf));
    alarm(0);
    EXPECT_FALSE(check.readable);
    EXPECT_FALSE(check.same);
}

} // namespace
