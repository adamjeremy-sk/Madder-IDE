// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A project's secret number: 16 random bytes as hexadecimal digits.

#include "project/project_token.h"

#include <array>

namespace madder {

namespace {

constexpr char kHex[] = "0123456789abcdef";

} // namespace

std::optional<std::string> make_project_token(const vermilion::KeySources& sources) {
    std::array<unsigned char, kProjectTokenBytes> bytes{};
    bool got = false;
    if (sources.kernel != nullptr) {
        got = sources.kernel(bytes.data(), bytes.size());
    }
    if (!got && sources.device != nullptr) {
        got = sources.device(bytes.data(), bytes.size());
    }
    if (!got) {
        return std::nullopt;
    }
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const unsigned char byte : bytes) {
        text.push_back(kHex[byte >> 4]);
        text.push_back(kHex[byte & 0x0f]);
    }
    return text;
}

bool is_project_token(std::string_view text) {
    if (text.size() != kProjectTokenBytes * 2) {
        return false;
    }
    for (const char c : text) {
        const bool digit = c >= '0' && c <= '9';
        const bool letter = c >= 'a' && c <= 'f';
        if (!digit && !letter) {
            return false;
        }
    }
    return true;
}

} // namespace madder
