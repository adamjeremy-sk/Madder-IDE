// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for terminal_text: control characters and invalid bytes made visible, the rest kept.

#include "core/terminal_text.h"

#include <gtest/gtest.h>

#include <string>
#include <string_view>

namespace {

using vermilion::terminal_text;

TEST(TerminalText, PlainNamesAreKept) {
    EXPECT_EQ(terminal_text(""), std::string(""));
    EXPECT_EQ(terminal_text("/home/me/notes.txt"), std::string("/home/me/notes.txt"));
    EXPECT_EQ(terminal_text("caf\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac \xf0\x9f\x98\x80.txt"),
              std::string("caf\xc3\xa9 \xe6\x97\xa5\xe6\x9c\xac \xf0\x9f\x98\x80.txt"));
    EXPECT_EQ(terminal_text("a\\b \\u001b ~"), std::string("a\\b \\u001b ~"));
}

TEST(TerminalText, EscapeCodesAreMadeVisible) {
    EXPECT_EQ(terminal_text("\x1b]0;title\x07"), std::string("\\u001b]0;title\\u0007"));
    EXPECT_EQ(terminal_text("\x1b[31mred\x1b[0m.txt"), std::string("\\u001b[31mred\\u001b[0m.txt"));
    EXPECT_EQ(terminal_text("\x1b]52;c;aGk=\x1b\\"), std::string("\\u001b]52;c;aGk=\\u001b\\"));
}

TEST(TerminalText, EveryC0CharacterAndDelAreMadeVisible) {
    EXPECT_EQ(terminal_text(std::string_view("a\0b", 3)), std::string("a\\u0000b"));
    EXPECT_EQ(terminal_text("\x01\x1f"), std::string("\\u0001\\u001f"));
    EXPECT_EQ(terminal_text("one\ttwo\nthree\rfour"),
              std::string("one\\u0009two\\u000athree\\u000dfour"));
    EXPECT_EQ(terminal_text("\x7f"), std::string("\\u007f"));
    EXPECT_EQ(terminal_text(" ~"), std::string(" ~"));
}

TEST(TerminalText, C1CharactersAreMadeVisible) {
    EXPECT_EQ(terminal_text("\xc2\x80"), std::string("\\u0080"));
    EXPECT_EQ(terminal_text("x\xc2\x9b"
                            "31m"),
              std::string("x\\u009b31m"));
    EXPECT_EQ(terminal_text("\xc2\x9f"), std::string("\\u009f"));
    EXPECT_EQ(terminal_text("\xc2\xa0\xc2\xbf"), std::string("\xc2\xa0\xc2\xbf"));
}

TEST(TerminalText, InvalidBytesAreShownByTheirValue) {
    EXPECT_EQ(terminal_text("caf\xe9.txt"), std::string("caf\\xe9.txt"));
    EXPECT_EQ(terminal_text("\x80"), std::string("\\x80"));
    EXPECT_EQ(terminal_text("\xc0\xaf"), std::string("\\xc0\\xaf"));
    EXPECT_EQ(terminal_text("\xed\xa0\x80"), std::string("\\xed\\xa0\\x80"));
    EXPECT_EQ(terminal_text("\xff"), std::string("\\xff"));
}

TEST(TerminalText, ACharacterCutShortAtTheEndIsShownByteByByte) {
    EXPECT_EQ(terminal_text("ok\xe6\x97"), std::string("ok\\xe6\\x97"));
    EXPECT_EQ(terminal_text("\xe6\x97x"), std::string("\\xe6\\x97x"));
    EXPECT_EQ(terminal_text(std::string_view("\xc3\0", 2)), std::string("\\xc3\\u0000"));
    // A view that ends inside a character: the bytes after the view are never read.
    EXPECT_EQ(terminal_text(std::string_view("\xe6\x97\xa5", 2)), std::string("\\xe6\\x97"));
}

TEST(TerminalText, TheReplacementCharacterOfADisplayNameIsKept) {
    EXPECT_EQ(terminal_text("caf\xef\xbf\xbd.txt"), std::string("caf\xef\xbf\xbd.txt"));
}

} // namespace
