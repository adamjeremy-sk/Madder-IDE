// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Writes the seeds of the LUKS2 header's fuzz target into the folder it is given
// (tests/project/fuzz/luks_seeds): honest headers in each state the key slots take, and each shape
// the header check refuses, all built by luks_fixture, so the same bytes come out on any machine.

#include <glib.h>

#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "luks_fixture.h"

namespace {

using luks_fixture::header_bytes;
using luks_fixture::honest;
using luks_fixture::with_field;
using luks_fixture::with_json;

// The honest header holding both key slots, with its JSON text's one `from` made `to`.
std::string edited(const std::string& from, const std::string& to) {
    const luks_fixture::Header both = honest();
    return header_bytes(both, luks_fixture::replaced(luks_fixture::json_text(both), from, to));
}

std::vector<std::pair<std::string, std::string>> seeds() {
    const std::string bytes = header_bytes(honest());
    const std::string json = luks_fixture::json_text(honest());
    const std::string salt0 = "\"salt\":\"" + luks_fixture::kSlotSalt0 + "\"}";
    const std::string kdf0 =
        "{\"type\":\"argon2id\",\"time\":4,\"memory\":1048576,\"cpus\":4," + salt0;
    const std::string cipher = "\"encryption\":\"aes-xts-plain64\",\"sector_size\"";
    const std::string null_cipher = "\"encryption\":\"cipher_null-ecb\",\"sector_size\"";
    luks_fixture::Header changed = honest({1, 0});
    changed.slots[1].area_offset = 548864;
    changed.digest_slots = {0, 1};
    luks_fixture::Header cheap = honest();
    luks_fixture::Header weak = honest();
    luks_fixture::Header slow = honest();
    for (luks_fixture::Slot& slot : cheap.slots) {
        slot.memory = 32;
    }
    weak.slots[1].memory = 524288;
    slow.slots[0].time = 33;
    std::string damaged = bytes;
    damaged[5000] = static_cast<char>(damaged[5000] ^ 1);
    std::string not_uuid = "x/../../etc\n";
    not_uuid.resize(40, '\0');
    return {
        {"honest_both", bytes},
        {"honest_password", header_bytes(honest({0}))},
        {"honest_recovery_only", header_bytes(honest({1}))},
        {"honest_changed", header_bytes(changed)},
        {"honest_cheap", header_bytes(cheap)},
        {"null_cipher", edited(cipher, null_cipher)},
        {"newer_second_copy",
         with_field(with_json(bytes, luks_fixture::replaced(json, cipher, null_cipher), 1),
                    luks_fixture::kSeqidAt, luks_fixture::big_endian(5), 1)},
        {"damaged_first_copy", damaged},
        {"token", edited("\"tokens\":{}", "\"tokens\":{\"0\":{\"type\":\"luks2-keyring\","
                                          "\"keyslots\":[\"0\"],\"key_description\":\"v\"}}")},
        {"third_key_slot", header_bytes(honest({0, 1, 2}))},
        {"pbkdf2_key_slot",
         edited(kdf0, "{\"type\":\"pbkdf2\",\"hash\":\"sha256\",\"iterations\":1000000," + salt0)},
        {"argon2id_under_floor", header_bytes(weak)},
        {"argon2id_over_ceiling", header_bytes(slow)},
        {"key_slot_priority",
         edited("\"0\":{\"type\":\"luks2\"", "\"0\":{\"priority\":2,\"type\":\"luks2\"")},
        {"reencryption_requirement", edited("\"keyslots_size\":\"16744448\"}",
                                            "\"keyslots_size\":\"16744448\",\"requirements\":{"
                                            "\"mandatory\":[\"online-reencrypt-v2\"]}}")},
        {"luks1", with_field(bytes, luks_fixture::kVersionAt, std::string("\x00\x01", 2))},
        {"luks_label", with_field(bytes, luks_fixture::kLabelAt, "My secret project")},
        {"subsystem", with_field(bytes, luks_fixture::kSubsystemAt, "vermilion")},
        {"sectors_512", edited("\"sector_size\":4096", "\"sector_size\":512")},
        {"header_64k",
         with_field(bytes, luks_fixture::kHeaderSizeAt, luks_fixture::big_endian(65536))},
        {"uuid_not_one", with_field(bytes, luks_fixture::kUuidAt, not_uuid)},
        {"uuid_upper_case",
         with_field(bytes, luks_fixture::kUuidAt, "BD93179A-8CB3-4187-BF0B-6BDD37E38C85")},
        {"json_without_nul", with_json(bytes, json + std::string(12288 - json.size(), '}'))},
        {"json_garbage_after_nul", with_json(bytes, json + std::string("\0x", 2))},
        {"json_two_values", with_json(bytes, "{}" + json)},
        {"json_name_twice", edited(cipher, "\"encryption\":\"cipher_null-ecb\"," + cipher)},
        {"unknown_key_top", edited("\"tokens\":{}", "\"tokens\":{},\"vermilion\":{}")},
        {"unknown_key_slot",
         edited("\"0\":{\"type\":\"luks2\"", "\"0\":{\"type\":\"luks2\",\"x\":\"y\"")},
        {"unknown_key_kdf",
         edited(salt0, "\"salt\":\"" + luks_fixture::kSlotSalt0 + "\",\"x\":1}")},
        {"unknown_key_segment",
         edited("\"sector_size\":4096}", "\"sector_size\":4096,\"flags\":[\"backup-previous\"]}")},
        {"unknown_key_digest", edited("\"hash\":\"sha256\",\"iterations\"",
                                      "\"hash\":\"sha256\",\"x\":1,\"iterations\"")},
        {"unknown_key_config",
         edited("\"keyslots_size\":\"16744448\"}",
                "\"keyslots_size\":\"16744448\",\"flags\":[\"allow-discards\"]}")},
        {"wrong_type", edited("\"sector_size\":4096", "\"sector_size\":\"4096\"")},
    };
}

} // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        std::fprintf(stderr, "Usage: %s FOLDER\n", argv[0]);
        return 2;
    }
    for (const auto& [name, bytes] : seeds()) {
        const std::string path = std::string(argv[1]) + "/" + name;
        g_autoptr(GError) error = nullptr;
        if (!g_file_set_contents(path.c_str(), bytes.data(), static_cast<gssize>(bytes.size()),
                                 &error)) {
            std::fprintf(stderr, "Could not write %s: %s\n", path.c_str(), error->message);
            return 1;
        }
    }
    return 0;
}
