// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A container's UUID made from random bytes and checked, its eight digits, the UUID derived from
// it for its file system, and its file's name.

#include "project/container_name.h"

#include <glib.h>

#include <algorithm>
#include <array>
#include <utility>

namespace madder {

namespace {

constexpr std::string_view kPartSuffix = ".part";
constexpr std::string_view kFsUuidSeed = "madder-fs ";

constexpr char kHex[] = "0123456789abcdef";
constexpr std::size_t kUuidBytes = 16;
constexpr std::size_t kUuidCharacters = 36;

bool is_hex_digit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

// Whether a dash stands at place `i` of a UUID's text.
bool is_dash_place(std::size_t i) {
    return i == 8 || i == 13 || i == 18 || i == 23;
}

// `bytes` made a version 4 UUID and written in 36 lower-case characters.
std::string version_4_text(std::array<unsigned char, kUuidBytes> bytes) {
    bytes[6] = static_cast<unsigned char>((bytes[6] & 0x0f) | 0x40); // version 4
    bytes[8] = static_cast<unsigned char>((bytes[8] & 0x3f) | 0x80); // the RFC's variant
    std::string uuid;
    for (const unsigned char byte : bytes) {
        if (is_dash_place(uuid.size())) {
            uuid.push_back('-');
        }
        uuid.push_back(kHex[byte >> 4]);
        uuid.push_back(kHex[byte & 0x0f]);
    }
    return uuid;
}

} // namespace

Result<std::string> make_container_uuid(const vermilion::KeySources& sources) {
    std::array<unsigned char, kUuidBytes> bytes{};
    const bool got = (sources.kernel != nullptr && sources.kernel(bytes.data(), bytes.size())) ||
                     (sources.device != nullptr && sources.device(bytes.data(), bytes.size()));
    if (!got) {
        return Result<std::string>::err(Error{kNoRandomReason});
    }
    return Result<std::string>::ok(version_4_text(bytes));
}

bool is_container_uuid(std::string_view text) {
    if (text.size() != kUuidCharacters) {
        return false;
    }
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (is_dash_place(i) ? text[i] != '-' : !is_hex_digit(text[i])) {
            return false;
        }
    }
    return true;
}

std::string container_digits(std::string_view uuid) {
    return is_container_uuid(uuid) ? std::string(uuid.substr(0, kContainerDigits)) : std::string();
}

bool is_container_digits(std::string_view digits) {
    if (digits.size() != kContainerDigits) {
        return false;
    }
    for (const char c : digits) {
        if (!is_hex_digit(c)) {
            return false;
        }
    }
    return true;
}

std::string container_fs_uuid(std::string_view luks_uuid) {
    if (!is_container_uuid(luks_uuid)) {
        return {};
    }
    const std::string seed = std::string(kFsUuidSeed) + std::string(luks_uuid);
    g_autoptr(GChecksum) sum = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(sum, reinterpret_cast<const guchar*>(seed.data()),
                      static_cast<gssize>(seed.size()));
    guint8 digest[32];
    gsize length = sizeof digest;
    g_checksum_get_digest(sum, digest, &length);
    std::array<unsigned char, kUuidBytes> bytes{};
    std::copy(digest, digest + kUuidBytes, bytes.begin());
    return version_4_text(bytes);
}

std::string container_file_name(std::string_view digits) {
    return std::string(digits) + std::string(kContainerSuffix);
}

bool is_container_file_name(std::string_view name) {
    return name.size() == kContainerDigits + kContainerSuffix.size() &&
           name.substr(kContainerDigits) == kContainerSuffix &&
           is_container_digits(name.substr(0, kContainerDigits));
}

std::string container_part_name(std::string_view file_name) {
    return "." + std::string(file_name) + std::string(kPartSuffix);
}

bool is_container_part_name(std::string_view name) {
    return name.size() > 1 + kPartSuffix.size() && name[0] == '.' &&
           name.substr(name.size() - kPartSuffix.size()) == kPartSuffix &&
           is_container_file_name(name.substr(1, name.size() - 1 - kPartSuffix.size()));
}

} // namespace madder
