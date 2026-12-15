// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for user.vpf: its tabs and folders read and written, every refusal, its seal, and a text
// that always reads back, whatever it is given.

#include <gtest/gtest.h>

#include <optional>
#include <string>
#include <vector>

#include "core/result.h"
#include "project/user_file.h"
#include "project/user_seal.h"

namespace {

using vermilion::Result;
using vermilion::UserFile;

const std::string kHead = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
const std::string kToken = "9f2c61d0a7b84e53c1f09d2e7a6b3c48";
// The seal of the file shown, worked out with another program (Python's hashlib and hmac).
const std::string kSeal = "9c050a168b0a249dcaa0e4efb31b7cc149468fb25dfc33c4c6121cde7578b4ff";

// The message `text` is refused with, after "Could not read u.vpf: "; "read" when it is read.
std::string refusal(const std::string& text) {
    const Result<UserFile> got = vermilion::parse_user_file(text, "u.vpf");
    if (got.is_ok()) {
        return "read";
    }
    const std::string start = "Could not read u.vpf: ";
    const std::string& message = got.error().message;
    EXPECT_EQ(message.substr(0, start.size()), start);
    return message.substr(start.size());
}

std::string text_of(const UserFile& file) {
    const Result<std::string> text = vermilion::user_file_text(file);
    EXPECT_TRUE(text.is_ok()) << (text.is_ok() ? std::string() : text.error().message);
    return text.value_or(std::string());
}

// What `file` is once it has been written and read.
UserFile round_trip(const UserFile& file) {
    const Result<UserFile> got = vermilion::parse_user_file(text_of(file), "u.vpf");
    EXPECT_TRUE(got.is_ok()) << (got.is_ok() ? std::string() : got.error().message);
    UserFile back = got.value_or(UserFile{});
    EXPECT_EQ(back.token, "");
    back.token = file.token;
    return back;
}

UserFile user(std::vector<std::string> tabs, std::optional<std::size_t> active,
              std::vector<std::string> folders = {}) {
    UserFile file;
    file.token = kToken;
    file.tabs = std::move(tabs);
    file.active = active;
    file.folders = std::move(folders);
    return file;
}

std::string with_tabs(const std::string& tabs) {
    return "<user format=\"1\"><tabs>" + tabs + "</tabs></user>";
}

const std::string kShown = kHead + "<user format=\"1\" seal=\"" + kSeal +
                           "\">\n"
                           "  <tabs>\n"
                           "    <tab>src/main.cpp</tab>\n"
                           "    <tab active=\"yes\">src/util.h</tab>\n"
                           "  </tabs>\n"
                           "  <folders>\n"
                           "    <folder>src</folder>\n"
                           "  </folders>\n"
                           "</user>\n";

TEST(UserFileTest, TheFileShownIsReadAndWritten) {
    const UserFile file = user({"src/main.cpp", "src/util.h"}, 1, {"src"});
    EXPECT_EQ(text_of(file), kShown);
    const Result<UserFile> got = vermilion::parse_user_file(kShown, "u.vpf");
    ASSERT_TRUE(got.is_ok());
    EXPECT_EQ(round_trip(file), file);
    EXPECT_EQ(got.value().tabs, file.tabs);
    EXPECT_FALSE(got.value().newer);
}

TEST(UserFileTest, FilesDifferInEachPart) {
    const UserFile file = user({"a"}, 0, {"b"});
    EXPECT_NE(file, user({"a"}, std::nullopt, {"b"}));
    EXPECT_NE(file, user({"c"}, 0, {"b"}));
    EXPECT_NE(file, user({"a"}, 0, {"c"}));
    UserFile other = file;
    other.token = "t";
    EXPECT_NE(file, other);
}

TEST(UserFileTest, AnEmptyFileHasNoLists) {
    EXPECT_EQ(text_of(user({}, std::nullopt)).substr(kHead.size()).find("<tabs"),
              std::string::npos);
    EXPECT_EQ(round_trip(user({}, std::nullopt)), user({}, std::nullopt));
    EXPECT_EQ(refusal("<user format=\"1\"><tabs/><folders/></user>"), "read");
}

TEST(UserFileTest, TheNumberIsNeverInTheText) {
    const std::string text = text_of(user({"a"}, 0, {"b"}));
    EXPECT_EQ(text.find(kToken), std::string::npos);
    EXPECT_TRUE(vermilion::is_sealed_by(vermilion::find_seal(text).value(), kToken));
}

TEST(UserFileTest, OnlyAProjectsNumberSeals) {
    for (const std::string& token : {std::string(), std::string("t"), std::string(33, 'a'),
                                     std::string(32, 'A'), std::string("\xe2\x80\x8b")}) {
        UserFile file;
        file.token = token;
        const Result<std::string> text = vermilion::user_file_text(file);
        ASSERT_FALSE(text.is_ok()) << token;
        EXPECT_EQ(text.error().message, "not a project's number");
    }
}

TEST(UserFileTest, CommentsAreNotTabs) {
    const Result<UserFile> got = vermilion::parse_user_file(
        with_tabs("<!--a--><tab>a</tab><!--b--><tab active=\"yes\">b</tab>"), "u.vpf");
    ASSERT_TRUE(got.is_ok());
    EXPECT_EQ(got.value().tabs, (std::vector<std::string>{"a", "b"}));
    EXPECT_EQ(got.value().active, std::optional<std::size_t>(1));
}

TEST(UserFileTest, ANewerFileIsReadForWhatIsKnown) {
    const Result<UserFile> got = vermilion::parse_user_file(
        "<user format=\"7\" seal=\"s\" x=\"y\"><breakpoints><tab>../x</tab></breakpoints>"
        "<tabs><pin>p</pin><tab line=\"4\">a</tab></tabs>"
        "<folders><link>l</link><folder>b</folder></folders></user>",
        "u.vpf");
    ASSERT_TRUE(got.is_ok());
    EXPECT_TRUE(got.value().newer);
    EXPECT_EQ(got.value().tabs, std::vector<std::string>{"a"});
    EXPECT_EQ(got.value().folders, std::vector<std::string>{"b"});
}

TEST(UserFileTest, APathThatLeavesTheProjectRefusesTheFile) {
    for (const char* bad : {"/etc/passwd", "../x", "a/../../b", "..", ""}) {
        EXPECT_EQ(refusal(with_tabs("<tab>" + std::string(bad) + "</tab>")),
                  "line 1, column 24: value of <tab> not a relative path inside the project")
            << bad;
    }
    EXPECT_EQ(refusal("<user format=\"1\"><folders><folder>/</folder></folders></user>"),
              "line 1, column 27: value of <folder> not a relative path inside the project");
    EXPECT_EQ(refusal(with_tabs("<tab>a&#9;b</tab>")),
              "line 1, column 24: value of <tab> has a character not allowed");
    EXPECT_EQ(refusal(with_tabs("<tab>" + std::string(4097, 'a') + "</tab>")),
              "line 1, column 24: value of <tab> too long (over 4,096 characters)");
}

TEST(UserFileTest, OneTabIsActiveAtMost) {
    EXPECT_EQ(refusal(with_tabs("<tab active=\"no\">a</tab>")),
              "line 1, column 24: value of attribute active on <tab> not yes");
    EXPECT_EQ(refusal(with_tabs("<tab active=\"\">a</tab>")),
              "line 1, column 24: value of attribute active on <tab> not yes");
    EXPECT_EQ(refusal(with_tabs("<tab active=\"yes\">a</tab><tab active=\"yes\">b</tab>")),
              "line 1, column 49: more than one active <tab>");
}

TEST(UserFileTest, WhatIsNotListedRefusesTheFile) {
    EXPECT_EQ(refusal("<user format=\"1\"><breakpoints/></user>"),
              "line 1, column 18: <breakpoints> not allowed here");
    EXPECT_EQ(refusal("<user format=\"1\"><tabs/><tabs/></user>"),
              "line 1, column 25: too many <tabs> (over 1)");
    EXPECT_EQ(refusal("<user format=\"1\" token=\"t\"/>"),
              "line 1, column 1: attribute token not allowed on <user>");
    EXPECT_EQ(refusal("<user/>"), "line 1, column 1: attribute format missing on <user>");
    EXPECT_EQ(refusal("<user format=\"0\"/>"),
              "line 1, column 1: value of attribute format on <user> not a format version");
    EXPECT_EQ(refusal(std::string(1024 * 1024 + 1, ' ')), "file too large (over 1 MiB)");
}

TEST(UserFileTest, WhatCannotBeHeldIsLeftOut) {
    const std::string long_path(4096, 'a');
    const UserFile got = round_trip(user({"/abs", "a & <b>", "x\ny", "\xff", "../up", "", " ",
                                          "caf\xc3\xa9", long_path, long_path + "a"},
                                         7, {"ok", "a/../b", "\xe2\x80\xae"}));
    EXPECT_EQ(got, user({"a & <b>", " ", "caf\xc3\xa9", long_path}, 2, {"ok"}));
    EXPECT_EQ(round_trip(user({"a", "/b", "c"}, 1)), user({"a", "c"}, std::nullopt));
    EXPECT_EQ(round_trip(user({"a"}, 5)), user({"a"}, std::nullopt));
}

TEST(UserFileTest, TheCountsAreKept) {
    const UserFile got = round_trip(
        user(std::vector<std::string>(1001, "t"), 1000, std::vector<std::string>(10001, "f")));
    EXPECT_EQ(got.tabs.size(), 1000u);
    EXPECT_EQ(got.active, std::nullopt);
    EXPECT_EQ(got.folders.size(), 10000u);
}

// Paths that need the most room: 4,096 characters of three bytes, or written as entities.
TEST(UserFileTest, TheTextNeverPassesItsLimit) {
    std::string wide;
    for (int i = 0; i < 4096; ++i) {
        wide += "\xe6\x97\xa5";
    }
    for (const std::string& path : {wide, std::string(4096, '&'), std::string(4096, '<')}) {
        const UserFile file =
            user(std::vector<std::string>(1000, path), 0, std::vector<std::string>(10, "f"));
        EXPECT_LE(text_of(file).size(), 1024u * 1024u);
        const UserFile got = round_trip(file);
        EXPECT_GT(got.tabs.size(), 45u);
        EXPECT_EQ(got.active, std::optional<std::size_t>(0));
        EXPECT_TRUE(got.folders.empty());
    }
}

TEST(UserFileTest, UserPaths) {
    for (const char* good : {"a", "src/main.cpp", "./a", "a//b", ".vermilion/project.vpf"}) {
        EXPECT_TRUE(vermilion::is_user_path(good)) << good;
    }
    for (const char* bad : {"", "/a", "..", "a/..", "a\tb", "\xc0\xaf"}) {
        EXPECT_FALSE(vermilion::is_user_path(bad)) << bad;
    }
}

} // namespace
