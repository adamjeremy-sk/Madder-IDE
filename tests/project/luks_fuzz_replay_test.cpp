// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Replays the LUKS2 header fuzz target's seeds and every input it has found
// (tests/project/fuzz/luks_seeds and luks_found) through luks_fuzz_one in every test run, so a
// fixed failure cannot come back unseen; and holds each seed to what its name says.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

#include "luks_fuzz_one.h"
#include "project/luks_header.h"

namespace {

namespace fs = std::filesystem;
using vermilion::LuksSlots;

std::string bytes_of(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

std::string check(const std::string& bytes) {
    return vermilion::luks_fuzz_one(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                    bytes.size());
}

// Whether `bytes` pass the header check at `floor` under any expectation.
bool passes(const std::string& bytes, const vermilion::LuksFloor& floor) {
    for (const LuksSlots expect : {LuksSlots::Password, LuksSlots::Both, LuksSlots::RecoveryOnly}) {
        if (vermilion::check_luks_header(bytes, floor, expect)) {
            return true;
        }
    }
    return false;
}

TEST(LuksFuzzReplay, EverySeedAndFoundInputHolds) {
    std::size_t seeds = 0;
    for (const std::string folder : {"luks_seeds", "luks_found"}) {
        const fs::path dir = fs::path(VERMILION_FUZZ_DIR) / folder;
        std::error_code ec;
        if (!fs::is_directory(dir, ec)) {
            continue;
        }
        for (const fs::directory_entry& entry : fs::directory_iterator(dir, ec)) {
            if (!entry.is_regular_file(ec)) {
                continue;
            }
            const std::string bytes = bytes_of(entry.path());
            EXPECT_EQ(check(bytes), std::string()) << entry.path().string();
            if (folder != "luks_seeds") {
                continue;
            }
            ++seeds;
            EXPECT_EQ(bytes.size(), vermilion::kLuksHeaderBytes) << entry.path().string();
            // An honest seed passes at the tests' cheap floor; every other is refused at
            // Vermilion's own.
            if (entry.path().filename().string().rfind("honest_", 0) == 0) {
                EXPECT_TRUE(passes(bytes, {32, 4})) << entry.path().string();
            } else {
                EXPECT_FALSE(passes(bytes, vermilion::kLuksFloor)) << entry.path().string();
            }
        }
    }
    EXPECT_EQ(seeds, 33u);
}

TEST(LuksFuzzReplay, TheChecksHoldForInputsOfAnySize) {
    EXPECT_EQ(check(""), std::string());
    EXPECT_EQ(check(std::string(32767, '\0')), std::string());
    EXPECT_EQ(check(std::string(40000, '\xff')), std::string());
}

} // namespace
