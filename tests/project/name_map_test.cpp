// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the name map: its lines read strictly, the function at an offset found, and a map
// refused unless it was made from the build of the program it is used with.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <cstdint>
#include <string>

#include "project/elf_build_id.h"
#include "project/name_map.h"
#include "project_test_util.h"

namespace {

const char kMap[] = "vermilion-names 1 00ff\n"
                    "0000000000001000 0000000000000010 _start\n"
                    "1010 20 main\n"
                    "1040 8 (anonymous namespace)::paint(int, char const*) [clone .cold]\n"
                    "2000 1 last\n";

TEST(NameMap, ReadsTheBuildIdAndTheFunctions) {
    const auto map = vermilion::parse_name_map(kMap);
    ASSERT_TRUE(map) << map.error().message;
    EXPECT_EQ(map.value().build_id(), "00ff");
    EXPECT_EQ(map.value().size(), 4u);
    const auto map_without_last_newline =
        vermilion::parse_name_map(std::string(kMap, sizeof kMap - 2));
    ASSERT_TRUE(map_without_last_newline);
    EXPECT_EQ(map_without_last_newline.value().size(), 4u);
}

TEST(NameMap, FindsTheFunctionHoldingAnOffset) {
    const auto map = vermilion::parse_name_map(kMap);
    ASSERT_TRUE(map);
    struct Case {
        std::uint64_t offset;
        const char* name; // nullptr: none
        std::uint64_t into;
    };
    const Case cases[] = {
        {0x0, nullptr, 0},
        {0xfff, nullptr, 0},
        {0x1000, "_start", 0},
        {0x100f, "_start", 0xf},
        {0x1010, "main", 0},
        {0x102f, "main", 0x1f},
        {0x1030, nullptr, 0},
        {0x1047, "(anonymous namespace)::paint(int, char const*) [clone .cold]", 7},
        {0x1048, nullptr, 0},
        {0x2000, "last", 0},
        {0x2001, nullptr, 0},
        {~0ull, nullptr, 0},
    };
    for (const Case& c : cases) {
        const auto found = map.value().lookup(c.offset);
        if (c.name == nullptr) {
            EXPECT_FALSE(found) << std::hex << c.offset;
            continue;
        }
        ASSERT_TRUE(found) << std::hex << c.offset;
        EXPECT_EQ(found->name, c.name) << std::hex << c.offset;
        EXPECT_EQ(found->offset, c.into) << std::hex << c.offset;
    }
}

TEST(NameMap, TakesUtf8NamesOfUpTo4096Bytes) {
    const std::string longest(vermilion::kNameMapMaxName, 'f');
    const auto map = vermilion::parse_name_map("vermilion-names 1 ab\n1000 10 " + longest +
                                               "\n2000 10 caf\xc3\xa9()\n");
    ASSERT_TRUE(map) << map.error().message;
    EXPECT_EQ(map.value().lookup(0x1000)->name, longest);
    EXPECT_EQ(map.value().lookup(0x2000)->name, "caf\xc3\xa9()");
}

TEST(NameMap, AnEmptyMapNamesNothing) {
    const auto map = vermilion::parse_name_map("vermilion-names 1 ab\n");
    ASSERT_TRUE(map);
    EXPECT_EQ(map.value().size(), 0u);
    EXPECT_FALSE(map.value().lookup(0x1000));
}

TEST(NameMap, RefusesALineOutOfForm) {
    struct Case {
        std::string text;
        int line;
    };
    const std::string head = "vermilion-names 1 ab\n";
    const Case cases[] = {
        {"", 1},
        {"\n", 1},
        {"vermilion-names 2 ab\n", 1},
        {"vermilion-names 1 abc\n", 1}, // an odd number of digits
        {"vermilion-names 1 AB\n", 1},  // upper case
        {"vermilion-names 1 \n", 1},    // no build ID
        {"vermilion-names 1 ab \n", 1}, // a space after it
        {"vermilion-names 1 " + std::string(130, 'a') + "\n", 1},
        {"Vermilion-names 1 ab\n", 1},
        {head + "1000 10\n", 2},                                // no name
        {head + "1000 10 \n", 2},                               // an empty name
        {head + "1000 0 f\n", 2},                               // size 0
        {head + "1000 10 f\n\n", 3},                            // an empty line
        {head + "1000 1G f\n", 2},                              // not hex
        {head + "1000 1A f\n", 2},                              // upper case
        {head + "11112222333344445 1 f\n", 2},                  // 17 digits
        {head + " 1000 10 f\n", 2},                             // a space first
        {head + "1000  10 f\n", 2},                             // two spaces
        {head + "1000 10 f\tg\n", 2},                           // a control character
        {head + "1000 10 f\x7f\n", 2},                          // DEL
        {head + "1000 10 f\xff\n", 2},                          // not UTF-8
        {head + "1000 10 f\xc3\n", 2},                          // a character cut in two
        {head + "1000 10 " + std::string(4097, 'f') + "\n", 2}, // a name of 4097 bytes
        {head + "1000 10 f\n1008 10 g\n", 3},                   // overlapping
        {head + "1000 10 f\n0800 10 g\n", 3},                   // not sorted
        {head + "1000 10 f\n1000 10 g\n", 3},                   // the same start twice
        {head + "ffffffffffffff00 100 f\n", 2},                 // past the end of the addresses
    };
    for (const Case& c : cases) {
        const auto map = vermilion::parse_name_map(c.text);
        ASSERT_FALSE(map) << c.text;
        EXPECT_EQ(map.error().message,
                  "line " + std::to_string(c.line) + " is not in the name map's form")
            << c.text;
    }
}

class NameMapFileTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        project_test::FolderTest::SetUp();
        program_ = ::open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
        ASSERT_GE(program_, 0);
        const auto id = vermilion::elf_build_id(program_);
        ASSERT_TRUE(id) << id.error().message;
        id_ = id.value();
    }

    void TearDown() override {
        ::close(program_);
        project_test::FolderTest::TearDown();
    }

    int program_ = -1;
    std::string id_; // the test program's build ID
};

TEST_F(NameMapFileTest, TakesAMapOfTheProgramsBuild) {
    make_file("p.names", "vermilion-names 1 " + id_ + "\n1000 10 f\n");
    const auto map = vermilion::read_name_map(at("p.names"), program_);
    ASSERT_TRUE(map) << map.error().message;
    EXPECT_EQ(map.value().build_id(), id_);
    EXPECT_EQ(map.value().lookup(0x1004)->name, "f");
}

TEST_F(NameMapFileTest, RefusesAMapOfAnotherBuild) {
    std::string other = id_;
    other[0] = other[0] == '0' ? '1' : '0';
    make_file("p.names", "vermilion-names 1 " + other + "\n1000 10 f\n");
    const auto map = vermilion::read_name_map(at("p.names"), program_);
    ASSERT_FALSE(map);
    EXPECT_EQ(map.error().message, "Could not use the name map " + at("p.names") +
                                       ": it was made for another build of the program");
}

TEST_F(NameMapFileTest, RefusesAMalformedMapAHugeOneAndNone) {
    make_file("bad.names", "vermilion-names 1 " + id_ + "\nnot a function\n");
    const auto bad = vermilion::read_name_map(at("bad.names"), program_);
    ASSERT_FALSE(bad);
    EXPECT_EQ(bad.error().message, "Could not use the name map " + at("bad.names") +
                                       ": line 2 is not in the name map's form");

    make_file("huge.names", "");
    ASSERT_EQ(::truncate(at("huge.names").c_str(), vermilion::kNameMapMaxBytes + 1), 0);
    const auto huge = vermilion::read_name_map(at("huge.names"), program_);
    ASSERT_FALSE(huge);
    EXPECT_EQ(huge.error().message,
              "Could not use the name map " + at("huge.names") + ": it is larger than 32 MiB");

    const auto none = vermilion::read_name_map(at("none.names"), program_);
    ASSERT_FALSE(none);
    EXPECT_EQ(none.error().message,
              "Could not use the name map " + at("none.names") + ": No such file or directory");
    make_folder("folder.names");
    const auto folder = vermilion::read_name_map(at("folder.names"), program_);
    ASSERT_FALSE(folder);
    EXPECT_EQ(folder.error().message,
              "Could not use the name map " + at("folder.names") + ": Is a directory");
}

TEST_F(NameMapFileTest, RefusesAMapWhenTheProgramHasNoBuildId) {
    make_file("p.names", "vermilion-names 1 " + id_ + "\n1000 10 f\n");
    make_file("not-elf", "#!/bin/sh\n");
    const int fd = ::open(at("not-elf").c_str(), O_RDONLY | O_CLOEXEC);
    ASSERT_GE(fd, 0);
    const auto map = vermilion::read_name_map(at("p.names"), fd);
    ::close(fd);
    ASSERT_FALSE(map);
    EXPECT_NE(map.error().message.find(": the program's build ID could not be read: it is too "
                                       "short to be an ELF file"),
              std::string::npos)
        << map.error().message;
}

} // namespace
