// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a container's name: the UUID made from its sources and checked, its eight digits, and
// the file's name.

#include "project/container_name.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstring>
#include <string>

#include "core/hash_key.h"
#include "luks_fixture.h"
#include "project/luks_header.h"

namespace {

using vermilion::is_container_file_name;
using vermilion::is_container_uuid;
using vermilion::make_container_uuid;

bool give_counting(unsigned char* out, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        out[i] = static_cast<unsigned char>(i * 17);
    }
    return true;
}

bool give_ones(unsigned char* out, std::size_t size) {
    std::memset(out, 0xff, size);
    return true;
}

bool fail(unsigned char* out, std::size_t size) {
    std::memset(out, 0x11, size);
    return false;
}

std::string made(const vermilion::KeySources& sources) {
    const auto uuid = make_container_uuid(sources);
    return uuid ? uuid.value() : uuid.error().message;
}

TEST(ContainerName, MakesAVersion4UuidFromTheFirstSourceThatGives) {
    EXPECT_EQ(made({give_counting, give_ones}), "00112233-4455-4677-8899-aabbccddeeff");
    EXPECT_EQ(made({fail, give_ones}), "ffffffff-ffff-4fff-bfff-ffffffffffff");
    EXPECT_EQ(made({nullptr, give_counting}), "00112233-4455-4677-8899-aabbccddeeff");
}

TEST(ContainerName, WithoutRandomBytesThereIsNoUuid) {
    EXPECT_EQ(made({fail, fail}), vermilion::kNoRandomReason);
    EXPECT_EQ(made({nullptr, nullptr}), vermilion::kNoRandomReason);
}

TEST(ContainerName, TheSystemsUuidsDifferAndPassTheHeaderCheck) {
    const std::string first = made(vermilion::system_key_sources());
    const std::string second = made(vermilion::system_key_sources());
    EXPECT_NE(first, second);
    for (const std::string& uuid : {first, second}) {
        ASSERT_TRUE(is_container_uuid(uuid)) << uuid;
        EXPECT_EQ(uuid[14], '4');
        EXPECT_NE(std::string("89ab").find(uuid[19]), std::string::npos) << uuid;
        luks_fixture::Header header = luks_fixture::honest();
        header.uuid = uuid;
        const auto checked = vermilion::check_luks_header(
            luks_fixture::header_bytes(header), vermilion::kLuksFloor, vermilion::LuksSlots::Both);
        ASSERT_TRUE(checked) << checked.error().message;
        EXPECT_EQ(checked.value().digits, vermilion::container_digits(uuid));
    }
}

TEST(ContainerName, TheFormOfAUuid) {
    EXPECT_TRUE(is_container_uuid(luks_fixture::kUuid));
    EXPECT_TRUE(is_container_uuid("00000000-0000-0000-0000-000000000000"));
    for (const char* bad :
         {"", "BD93179A-8CB3-4187-BF0B-6BDD37E38C85", "bd93179a-8cb3-4187-bf0b-6bdd37e38c8g",
          "bd93179a-8cb3-4187-bf0b-6bdd37e38c8", "bd93179a-8cb3-4187-bf0b-6bdd37e38c85a",
          "bd93179a08cb3-4187-bf0b-6bdd37e38c85"}) {
        EXPECT_FALSE(is_container_uuid(bad)) << bad;
    }
}

TEST(ContainerName, TheDigitsNameTheFile) {
    EXPECT_EQ(vermilion::container_digits(luks_fixture::kUuid), "bd93179a");
    EXPECT_EQ(vermilion::container_digits("bd93179a"), "");
    EXPECT_EQ(vermilion::container_file_name("bd93179a"), "bd93179a.madder");
    EXPECT_TRUE(is_container_file_name("bd93179a.madder"));
    EXPECT_TRUE(is_container_file_name("00000000.madder"));
    for (const char* bad :
         {"", "bd93179a", "bd93179.madder", "bd93179a0.madder", "BD93179A.madder", "bd93179a.PVP",
          "bd93179g.madder", "bd93179a.madder.bak", "x/bd93179a.madder"}) {
        EXPECT_FALSE(is_container_file_name(bad)) << bad;
    }
}

TEST(ContainerName, TheFileSystemsUuidIsDerivedFromTheContainers) {
    // SHA-256 of "vermilion-fs bd93179a-8cb3-4187-bf0b-6bdd37e38c85", its first 16 bytes made
    // version 4 (worked out apart, with Python's hashlib).
    const std::string derived = vermilion::container_fs_uuid(luks_fixture::kUuid);
    EXPECT_EQ(derived, "4021ec22-1049-4df3-a8ca-05c3ae4c12d4");
    EXPECT_EQ(vermilion::container_fs_uuid(luks_fixture::kUuid), derived); // the same each time
    EXPECT_NE(derived, luks_fixture::kUuid);
    const std::string other = vermilion::container_fs_uuid("00000000-0000-0000-0000-000000000000");
    for (const std::string& uuid : {derived, other}) {
        ASSERT_TRUE(is_container_uuid(uuid)) << uuid;
        EXPECT_EQ(uuid[14], '4') << uuid;
        EXPECT_NE(std::string("89ab").find(uuid[19]), std::string::npos) << uuid;
    }
    EXPECT_NE(other, derived);
    for (const char* bad : {"", "bd93179a", "BD93179A-8CB3-4187-BF0B-6BDD37E38C85"}) {
        EXPECT_EQ(vermilion::container_fs_uuid(bad), "") << bad;
    }
}

TEST(ContainerName, TheFormOfTheDigits) {
    EXPECT_TRUE(vermilion::is_container_digits("bd93179a"));
    EXPECT_TRUE(vermilion::is_container_digits("00000000"));
    const std::string with_nul("bd93179\0", 8);
    for (const std::string& bad :
         {std::string(), std::string("bd93179"), std::string("bd93179a0"), std::string("BD93179A"),
          std::string("bd93179g"), std::string("bd93179a.madder"), std::string("../93179"),
          with_nul}) {
        EXPECT_FALSE(vermilion::is_container_digits(bad)) << bad;
    }
}

} // namespace
