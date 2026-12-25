// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the LUKS2 header check against headers the real cryptsetup writes, at a cheap cost, with
// Vermilion's command line: the check accepts them, and luks_fixture builds the same bytes. They
// fail, rather than skip, without cryptsetup.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <json-glib/json-glib.h>
#include <unistd.h>

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "luks_fixture.h"
#include "project/luks_header.h"
#include "project/luks_json.h"
#include "project_test_util.h"

namespace {

using vermilion::LuksFloor;
using vermilion::LuksSlots;

// The tests' cheap cost, named on every command as Vermilion names its own, and the floor that
// matches it.
const std::vector<std::string> kCheapCost = {
    "--pbkdf",          "argon2id", "--pbkdf-memory", "32", "--pbkdf-force-iterations", "4",
    "--pbkdf-parallel", "4"};
constexpr LuksFloor kCheapFloor{32, 4};

// cryptsetup on PATH, else where Ubuntu puts it; empty when there is none.
std::string cryptsetup_program() {
    g_autofree char* found = g_find_program_in_path("cryptsetup");
    if (found != nullptr) {
        return found;
    }
    for (const char* path : {"/usr/sbin/cryptsetup", "/sbin/cryptsetup"}) {
        if (g_file_test(path, G_FILE_TEST_IS_EXECUTABLE)) {
            return path;
        }
    }
    return {};
}

// The offset of the first byte where `a` and `b` differ, for a failure's message.
std::size_t first_difference(const std::string& a, const std::string& b) {
    std::size_t i = 0;
    while (i < a.size() && i < b.size() && a[i] == b[i]) {
        ++i;
    }
    return i;
}

// The values of a real header that the fixture takes, read from its bytes and its JSON in the
// order cryptsetup wrote them.
luks_fixture::Header fixture_of(const std::string& bytes) {
    luks_fixture::Header header;
    header.uuid = bytes.substr(luks_fixture::kUuidAt, 36);
    header.seqid = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        header.seqid = (header.seqid << 8) | static_cast<unsigned char>(bytes[16 + i]);
    }
    header.first_salt = bytes.substr(luks_fixture::kSaltAt, 64);
    header.second_salt = bytes.substr(16384 + luks_fixture::kSaltAt, 64);
    const std::string text = bytes.substr(4096, 12288).c_str();
    g_autoptr(JsonParser) parser = json_parser_new();
    EXPECT_TRUE(json_parser_load_from_data(parser, text.c_str(), -1, nullptr));
    JsonObject* top = json_node_get_object(json_parser_get_root(parser));
    JsonObject* keyslots = json_object_get_object_member(top, "keyslots");
    g_autoptr(GList) names = json_object_get_members(keyslots);
    for (GList* name = names; name != nullptr; name = name->next) {
        JsonObject* slot = json_object_get_object_member(keyslots, static_cast<char*>(name->data));
        JsonObject* kdf = json_object_get_object_member(slot, "kdf");
        luks_fixture::Slot fixture;
        fixture.id = std::atoi(static_cast<char*>(name->data));
        fixture.area_offset = std::strtoull(
            json_object_get_string_member(json_object_get_object_member(slot, "area"), "offset"),
            nullptr, 10);
        fixture.time = json_object_get_int_member(kdf, "time");
        fixture.memory = json_object_get_int_member(kdf, "memory");
        fixture.cpus = json_object_get_int_member(kdf, "cpus");
        fixture.salt = json_object_get_string_member(kdf, "salt");
        header.slots.push_back(fixture);
    }
    JsonObject* digest =
        json_object_get_object_member(json_object_get_object_member(top, "digests"), "0");
    JsonArray* digest_slots = json_object_get_array_member(digest, "keyslots");
    for (guint i = 0; i < json_array_get_length(digest_slots); ++i) {
        header.digest_slots.push_back(std::atoi(json_array_get_string_element(digest_slots, i)));
    }
    header.digest_iterations = json_object_get_int_member(digest, "iterations");
    header.digest_salt = json_object_get_string_member(digest, "salt");
    header.digest = json_object_get_string_member(digest, "digest");
    return header;
}

class LuksHeaderCryptsetup : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        program_ = cryptsetup_program();
        ASSERT_FALSE(program_.empty())
            << "cryptsetup is not installed: these tests need it (the package cryptsetup-bin)";
        make_file("password", "correct horse battery staple");
        make_file("recovery", "0123456789ABCDEFGHJKMNPQRSTVWXYZ01234567");
        make_file("new password", "a new password, long enough");
        make_file("c.madder", "");
        std::filesystem::resize_file(at("c.madder"), 17 * 1024 * 1024);
        g_autofree char* uuid = g_uuid_string_random();
        uuid_ = uuid;
    }

    // Runs cryptsetup with `arguments`, the cheap cost after the first two when `cost` is set; a
    // fatal failure when it does not succeed.
    void run(std::vector<std::string> arguments, bool cost) {
        std::vector<char*> argv = {program_.data()};
        if (cost) {
            arguments.insert(arguments.begin() + 2, kCheapCost.begin(), kCheapCost.end());
        }
        for (std::string& argument : arguments) {
            argv.push_back(argument.data());
        }
        argv.push_back(nullptr);
        g_autofree char* err = nullptr;
        int status = 0;
        g_autoptr(GError) error = nullptr;
        const bool spawned = g_spawn_sync(nullptr, argv.data(), nullptr, G_SPAWN_STDOUT_TO_DEV_NULL,
                                          nullptr, nullptr, nullptr, &err, &status, &error);
        ASSERT_TRUE(spawned) << error->message;
        ASSERT_TRUE(g_spawn_check_wait_status(status, nullptr))
            << arguments.front() << ": " << (err != nullptr ? err : "");
    }

    // Vermilion's command line (luks_commands, step 4), the password from a file.
    void format() {
        run({"luksFormat",
             "--batch-mode",
             "--type",
             "luks2",
             "--cipher",
             "aes-xts-plain64",
             "--key-size",
             "512",
             "--hash",
             "sha256",
             "--sector-size",
             "4096",
             "--luks2-metadata-size",
             "16k",
             "--luks2-keyslots-size",
             std::to_string(vermilion::kLuksKeyslotsBytes),
             "--uuid",
             uuid_,
             "--key-file=" + at("password"),
             at("c.madder")},
            true);
    }

    void add_key(int slot, const std::string& existing, const std::string& added) {
        run({"luksAddKey", "--batch-mode", "--new-key-slot", std::to_string(slot),
             "--key-file=" + at(existing), at("c.madder"), at(added)},
            true);
    }

    // What the check says of the file's header, read through a descriptor.
    vermilion::Result<vermilion::LuksHeader> check(LuksSlots expect,
                                                   const LuksFloor& floor = kCheapFloor) {
        const int fd = ::open(at("c.madder").c_str(), O_RDONLY | O_CLOEXEC);
        EXPECT_GE(fd, 0);
        auto header = vermilion::read_luks_header(fd, at("c.madder"), floor, expect);
        ::close(fd);
        return header;
    }

    // The first 32 KiB of the container, as the check reads them.
    std::string header_of_file() const {
        std::ifstream in(at("c.madder"), std::ios::binary);
        std::string bytes(vermilion::kLuksHeaderBytes, '\0');
        in.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        bytes.resize(static_cast<std::size_t>(in.gcount()));
        return bytes;
    }

    // Whether the fixture, given the real header's values, builds the very same 32 KiB.
    void expect_fixture_builds_it() {
        const std::string real = header_of_file();
        const std::string built = luks_fixture::header_bytes(fixture_of(real));
        EXPECT_TRUE(built == real)
            << "first difference at byte " << first_difference(built, real) << "\n"
            << real.substr(4096, 1200).c_str();
    }

    std::string program_;
    std::string uuid_;
};

TEST_F(LuksHeaderCryptsetup, AFormattedContainerHasTheShapeTheFixtureBuilds) {
    ASSERT_NO_FATAL_FAILURE(format());
    const auto header = check(LuksSlots::Password);
    ASSERT_TRUE(header) << header.error().message;
    EXPECT_EQ(header.value().uuid, uuid_);
    EXPECT_EQ(header.value().digits, uuid_.substr(0, 8));
    EXPECT_EQ(header.value().slots, (std::vector<int>{0}));
    EXPECT_EQ(header.value().fingerprint, vermilion::luks_fingerprint(header_of_file()));
    // --pbkdf-force-iterations makes cryptsetup skip its benchmark, so the digest always takes
    // PBKDF2's least number of iterations, which the check now requires exactly.
    EXPECT_EQ(fixture_of(header_of_file()).digest_iterations, vermilion::kLuksDigestIterations);
    EXPECT_EQ(vermilion::kLuksDigestIterations, 1000);
    expect_fixture_builds_it();
    // At Vermilion's own floor the cheap cost is refused.
    const auto own_floor = check(LuksSlots::Password, vermilion::kLuksFloor);
    ASSERT_FALSE(own_floor);
    EXPECT_EQ(own_floor.error().message,
              "Could not open " + at("c.madder") + ": " + vermilion::luks_weaker_reason(0));
}

TEST_F(LuksHeaderCryptsetup, TheRecoveryKeyMakesBothKeySlots) {
    ASSERT_NO_FATAL_FAILURE(format());
    ASSERT_NO_FATAL_FAILURE(add_key(1, "password", "recovery"));
    const auto header = check(LuksSlots::Both);
    ASSERT_TRUE(header) << header.error().message;
    EXPECT_EQ(header.value().slots, (std::vector<int>{0, 1}));
    expect_fixture_builds_it();
    EXPECT_FALSE(check(LuksSlots::Password));
    EXPECT_FALSE(check(LuksSlots::RecoveryOnly));
}

TEST_F(LuksHeaderCryptsetup, AChangedPasswordAndAResetStayAccepted) {
    ASSERT_NO_FATAL_FAILURE(format());
    ASSERT_NO_FATAL_FAILURE(add_key(1, "password", "recovery"));
    ASSERT_NO_FATAL_FAILURE(
        run({"luksChangeKey", "--batch-mode", "--key-slot", "0", "--key-file=" + at("password"),
             at("c.madder"), at("new password")},
            true));
    const auto changed = check(LuksSlots::Both);
    ASSERT_TRUE(changed) << changed.error().message;
    expect_fixture_builds_it();
    // A reset with the recovery key: slot 0 removed, then made anew from the recovery key.
    ASSERT_NO_FATAL_FAILURE(
        run({"luksKillSlot", "--batch-mode", "--key-file=" + at("recovery"), at("c.madder"), "0"},
            false));
    const auto between = check(LuksSlots::RecoveryOnly);
    ASSERT_TRUE(between) << between.error().message;
    EXPECT_EQ(between.value().slots, (std::vector<int>{1}));
    expect_fixture_builds_it();
    ASSERT_NO_FATAL_FAILURE(add_key(0, "recovery", "password"));
    const auto reset = check(LuksSlots::Both);
    ASSERT_TRUE(reset) << reset.error().message;
    expect_fixture_builds_it();
}

} // namespace
