// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A container's UUID made from random bytes and checked, its eight digits, and its file's name.

#include "project/container_name.h"

#include <array>
#include <utility>

namespace vermilion {

namespace {

constexpr std::string_view kPartSuffix = ".part";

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

} // namespace

Result<std::string> make_container_uuid(const KeySources& sources) {
    std::array<unsigned char, kUuidBytes> bytes{};
    const bool got = (sources.kernel != nullptr && sources.kernel(bytes.data(), bytes.size())) ||
                     (sources.device != nullptr && sources.device(bytes.data(), bytes.size()));
    if (!got) {
        return Result<std::string>::err(Error{kNoRandomReason});
    }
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
    return Result<std::string>::ok(std::move(uuid));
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

std::string container_file_name(std::string_view digits) {
    return std::string(digits) + std::string(kContainerSuffix);
}

bool is_container_file_name(std::string_view name) {
    if (name.size() != kContainerDigits + kContainerSuffix.size() ||
        name.substr(kContainerDigits) != kContainerSuffix) {
        return false;
    }
    for (const char c : name.substr(0, kContainerDigits)) {
        if (!is_hex_digit(c)) {
            return false;
        }
    }
    return true;
}

std::string container_part_name(std::string_view file_name) {
    return "." + std::string(file_name) + std::string(kPartSuffix);
}

bool is_container_part_name(std::string_view name) {
    return name.size() > 1 + kPartSuffix.size() && name[0] == '.' &&
           name.substr(name.size() - kPartSuffix.size()) == kPartSuffix &&
           is_container_file_name(name.substr(1, name.size() - 1 - kPartSuffix.size()));
}

} // namespace vermilion
