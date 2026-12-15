// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The seal of user.vpf: found in a text, made and checked with GLib's SHA-256 and HMAC.

#include "project/user_seal.h"

#include <glib.h>

#include <cstddef>
#include <string>
#include <string_view>

#include "project/project_token.h"

namespace vermilion {

namespace {

// The position of the seal's first digit, or npos: the first ` seal="`, then 64 lowercase
// hexadecimal digits, then a `"`; when that first one is not like that there is no seal.
std::size_t seal_digit_start(std::string_view bytes) {
    const std::size_t marker = bytes.find(" seal=\"");
    if (marker == std::string_view::npos) {
        return std::string_view::npos;
    }
    const std::size_t start = marker + 7;
    if (start + kSealDigits + 1 > bytes.size()) {
        return std::string_view::npos;
    }
    for (std::size_t i = 0; i < kSealDigits; ++i) {
        const char c = bytes[start + i];
        const bool digit = c >= '0' && c <= '9';
        const bool letter = c >= 'a' && c <= 'f';
        if (!digit && !letter) {
            return std::string_view::npos;
        }
    }
    if (bytes[start + kSealDigits] != '"') {
        return std::string_view::npos;
    }
    return start;
}

// The SHA-256 of the text with kNoSeal in the place of the digits, in hexadecimal digits.
std::string digest_of(std::string_view bytes, std::size_t start) {
    g_autoptr(GChecksum) checksum = g_checksum_new(G_CHECKSUM_SHA256);
    g_checksum_update(checksum, reinterpret_cast<const guchar*>(bytes.data()),
                      static_cast<gssize>(start));
    g_checksum_update(checksum, reinterpret_cast<const guchar*>(kNoSeal),
                      static_cast<gssize>(kSealDigits));
    const std::size_t after = start + kSealDigits;
    g_checksum_update(checksum, reinterpret_cast<const guchar*>(bytes.data() + after),
                      static_cast<gssize>(bytes.size() - after));
    return g_checksum_get_string(checksum);
}

// The HMAC-SHA-256 of the digest's digits with the number's 32 digits as the key.
std::string seal_of(const std::string& digest, const std::string& token) {
    g_autofree char* hex = g_compute_hmac_for_string(
        G_CHECKSUM_SHA256, reinterpret_cast<const guchar*>(token.data()),
        static_cast<gsize>(token.size()), digest.c_str(), static_cast<gssize>(digest.size()));
    return hex;
}

} // namespace

std::optional<FileSeal> find_seal(std::string_view bytes) {
    const std::size_t start = seal_digit_start(bytes);
    if (start == std::string_view::npos) {
        return std::nullopt;
    }
    FileSeal seal;
    seal.digits.assign(bytes.substr(start, kSealDigits));
    seal.digest = digest_of(bytes, start);
    return seal;
}

bool is_sealed_by(const FileSeal& seal, const std::string& token) {
    if (!is_project_token(token)) {
        return false;
    }
    return seal_of(seal.digest, token) == seal.digits;
}

std::string seal_text(std::string text, const std::string& token) {
    const std::size_t start = seal_digit_start(text);
    if (start == std::string_view::npos) {
        return text;
    }
    const std::string digest = digest_of(text, start);
    const std::string seal = seal_of(digest, token);
    text.replace(start, kSealDigits, seal);
    return text;
}

} // namespace vermilion
