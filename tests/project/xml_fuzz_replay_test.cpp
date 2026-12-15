// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Replays the XML fuzz target's seeds and every input it has found (tests/project/fuzz/seeds and
// found) through xml_fuzz_one in every test run, so a fixed failure cannot come back unseen.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "xml_fuzz_one.h"

namespace {

namespace fs = std::filesystem;

// The bytes of the file at `path`.
std::string bytes_of(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string check(const std::string& bytes) {
    return vermilion::xml_fuzz_one(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                   bytes.size());
}

TEST(XmlFuzzReplay, EverySeedAndFoundInputHolds) {
    std::size_t seeds = 0;
    for (const char* folder : {"seeds", "found"}) {
        const fs::path dir = fs::path(VERMILION_FUZZ_DIR) / folder;
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) {
            continue;
        }
        for (const fs::directory_entry& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            EXPECT_EQ(check(bytes_of(entry.path())), std::string()) << entry.path().string();
            if (std::string(folder) == "seeds") {
                ++seeds;
            }
        }
    }
    EXPECT_EQ(seeds, 13u);
}

TEST(XmlFuzzReplay, TheChecksHoldForEveryKindOfInput) {
    EXPECT_EQ(check(""), std::string());
    EXPECT_EQ(check("<a"), std::string());
    EXPECT_EQ(check(std::string("\xff\xfe<\0a\0/\0>\0", 10)), std::string());
    EXPECT_EQ(check("<!DOCTYPE a><a/>"), std::string());
    EXPECT_EQ(check("<project format=\"1\"><name>W</name></project>"), std::string());
    EXPECT_EQ(check("<p> a <b>x</b>\n c <!--d--><?e f?></p>"), std::string());
    EXPECT_EQ(check(std::string("<a>\xc3\xa9</a>\0", 10)), std::string());
}

} // namespace
