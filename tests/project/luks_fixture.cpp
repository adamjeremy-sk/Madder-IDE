// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// LUKS2 headers built in code: the JSON template of Vermilion's command line, the binary fields of
// both copies and their SHA-256 checksums.

#include "luks_fixture.h"

#include <glib.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "project/luks_header.h"

namespace luks_fixture {

namespace {

constexpr std::size_t kCopy = vermilion::kLuksCopyBytes;
constexpr std::uint64_t kAreaBytes = 258048;

std::string quoted(const std::string& text) {
    return "\"" + text + "\"";
}

// The binary fields of one copy at `offset` (0 or 16384), its checksum not yet made.
std::string binary_copy(const Header& header, std::uint64_t offset) {
    std::string copy(vermilion::kLuksBinaryBytes, '\0');
    copy.replace(0, 6,
                 offset == 0 ? std::string("LUKS\xba\xbe", 6) : std::string("SKUL\xba\xbe", 6));
    copy.replace(kVersionAt, 2, std::string("\x00\x02", 2));
    copy.replace(kHeaderSizeAt, 8, big_endian(kCopy));
    copy.replace(kSeqidAt, 8, big_endian(header.seqid));
    copy.replace(kChecksumAlgorithmAt, 6, "sha256");
    copy.replace(kSaltAt, 64, offset == 0 ? header.first_salt : header.second_salt);
    copy.replace(kUuidAt, header.uuid.size(), header.uuid);
    copy.replace(kHeaderOffsetAt, 8, big_endian(offset));
    return copy;
}

// The SHA-256 of `copy` with its checksum field zeroed, written into that field.
void seal(std::string& copy) {
    copy.replace(kChecksumAt, 64, std::string(64, '\0'));
    std::string digest(32, '\0');
    gsize length = digest.size();
    g_autoptr(GChecksum) checksum = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(checksum, reinterpret_cast<const guchar*>(copy.data()),
                      static_cast<gssize>(copy.size()));
    g_checksum_get_digest(checksum, reinterpret_cast<guint8*>(digest.data()), &length);
    copy.replace(kChecksumAt, 32, digest);
}

// The copies `copy` names: 0, 1, or both for -1.
std::vector<std::size_t> copies(int copy) {
    if (copy < 0) {
        return {0, 1};
    }
    return {static_cast<std::size_t>(copy)};
}

} // namespace

Header honest(const std::vector<int>& ids) {
    Header header;
    for (const int id : ids) {
        Slot slot;
        slot.id = id;
        slot.area_offset =
            vermilion::kLuksHeaderBytes + static_cast<std::uint64_t>(id) * kAreaBytes;
        slot.salt = id == 0 ? kSlotSalt0 : kSlotSalt1;
        header.slots.push_back(slot);
        header.digest_slots.push_back(id);
    }
    return header;
}

std::string slot_text(const Header& header, int id) {
    for (const Slot& slot : header.slots) {
        if (slot.id != id) {
            continue;
        }
        return "{\"type\":\"luks2\",\"key_size\":64,"
               "\"af\":{\"type\":\"luks1\",\"stripes\":4000,\"hash\":\"sha256\"},"
               "\"area\":{\"type\":\"raw\",\"offset\":" +
               quoted(std::to_string(slot.area_offset)) +
               ",\"size\":\"258048\",\"encryption\":\"aes-xts-plain64\",\"key_size\":64},"
               "\"kdf\":{\"type\":\"argon2id\",\"time\":" +
               std::to_string(slot.time) + ",\"memory\":" + std::to_string(slot.memory) +
               ",\"cpus\":" + std::to_string(slot.cpus) + ",\"salt\":" + quoted(slot.salt) + "}}";
    }
    ADD_FAILURE() << "no key slot " << id;
    return {};
}

std::string json_text(const Header& header) {
    std::string slots;
    for (const Slot& slot : header.slots) {
        slots += (slots.empty() ? "" : ",") + quoted(std::to_string(slot.id)) + ":" +
                 slot_text(header, slot.id);
    }
    std::string digest_slots;
    for (const int id : header.digest_slots) {
        digest_slots += (digest_slots.empty() ? "" : ",") + quoted(std::to_string(id));
    }
    return "{\"keyslots\":{" + slots +
           "},\"tokens\":{},"
           "\"segments\":{\"0\":{\"type\":\"crypt\",\"offset\":\"16777216\",\"size\":\"dynamic\","
           "\"iv_tweak\":\"0\",\"encryption\":\"aes-xts-plain64\",\"sector_size\":4096}},"
           "\"digests\":{\"0\":{\"type\":\"pbkdf2\",\"keyslots\":[" +
           digest_slots + "],\"segments\":[\"0\"],\"hash\":\"sha256\",\"iterations\":" +
           std::to_string(header.digest_iterations) + ",\"salt\":" + quoted(header.digest_salt) +
           ",\"digest\":" + quoted(header.digest) +
           "}},"
           "\"config\":{\"json_size\":\"12288\",\"keyslots_size\":\"16744448\"}}";
}

std::string header_bytes(const Header& header, const std::string& json) {
    std::string bytes =
        binary_copy(header, 0) + std::string(kCopy - vermilion::kLuksBinaryBytes, '\0') +
        binary_copy(header, kCopy) + std::string(kCopy - vermilion::kLuksBinaryBytes, '\0');
    return with_json(bytes, json);
}

std::string header_bytes(const Header& header) {
    return header_bytes(header, json_text(header));
}

std::string resealed(std::string bytes) {
    for (const std::size_t copy : copies(-1)) {
        std::string part = bytes.substr(copy * kCopy, kCopy);
        seal(part);
        bytes.replace(copy * kCopy, kCopy, part);
    }
    return bytes;
}

std::string with_field(std::string bytes, std::size_t offset, const std::string& value, int copy) {
    for (const std::size_t which : copies(copy)) {
        bytes.replace(which * kCopy + offset, value.size(), value);
    }
    return resealed(bytes);
}

std::string with_json(std::string bytes, const std::string& area, int copy) {
    const std::size_t room = kCopy - kJsonAt;
    std::string padded = area.substr(0, room);
    padded.resize(room, '\0');
    return with_field(bytes, kJsonAt, padded, copy);
}

std::string replaced(const std::string& text, const std::string& from, const std::string& to) {
    const std::size_t at = text.find(from);
    if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) {
        ADD_FAILURE() << "not there exactly once: " << from;
        return text;
    }
    std::string result = text;
    result.replace(at, from.size(), to);
    return result;
}

std::string big_endian(std::uint64_t value) {
    std::string bytes(8, '\0');
    for (int i = 7; i >= 0; --i) {
        bytes[static_cast<std::size_t>(i)] = static_cast<char>(value & 0xff);
        value >>= 8;
    }
    return bytes;
}

} // namespace luks_fixture
