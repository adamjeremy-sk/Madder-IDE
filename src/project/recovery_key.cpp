// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The recovery key made, shown and read back, and the password's rule.

#include "project/recovery_key.h"

#include <glib.h>
#include <string.h>

#include <array>
#include <utility>

#include "project/container_name.h"

namespace madder {

namespace {

constexpr std::size_t kGroupSymbols = 5;

// The symbol `c` stands for as typed, upper case and the look-alikes read as kRecoveryKeyAlphabet
// has them; '\0' for one that is not in it.
char typed_symbol(char c) {
    c = g_ascii_toupper(c);
    if (c == 'O') {
        return '0';
    }
    if (c == 'I' || c == 'L') {
        return '1';
    }
    return kRecoveryKeyAlphabet.find(c) != std::string_view::npos ? c : '\0';
}

} // namespace

Result<std::string> make_recovery_key(const vermilion::KeySources& sources) {
    std::array<unsigned char, kRecoveryKeyBytes> bytes{};
    const bool got = (sources.kernel != nullptr && sources.kernel(bytes.data(), bytes.size())) ||
                     (sources.device != nullptr && sources.device(bytes.data(), bytes.size()));
    if (!got) {
        explicit_bzero(bytes.data(), bytes.size());
        return Result<std::string>::err(Error{kNoRandomReason});
    }
    // Five bits at a time, the first byte's highest bits first.
    std::string key;
    key.reserve(kRecoveryKeySymbols);
    unsigned bits = 0;
    unsigned held = 0;
    for (const unsigned char byte : bytes) {
        bits = ((bits << 8) | byte) & 0x1fffu;
        held += 8;
        while (held >= 5) {
            held -= 5;
            key.push_back(kRecoveryKeyAlphabet[(bits >> held) & 0x1fu]);
        }
    }
    explicit_bzero(bytes.data(), bytes.size());
    explicit_bzero(&bits, sizeof bits);
    return Result<std::string>::ok(std::move(key));
}

std::string show_recovery_key(std::string_view key) {
    std::string shown;
    for (std::size_t i = 0; i < key.size(); i += kGroupSymbols) {
        if (i > 0) {
            shown.push_back('-');
        }
        shown.append(key.substr(i, kGroupSymbols));
    }
    return shown;
}

Result<std::string> read_recovery_key(std::string_view typed) {
    std::string key;
    key.reserve(kRecoveryKeySymbols); // never moved, so no copy of it is left behind
    for (const char c : typed) {
        if (g_ascii_isspace(c) || c == '-') {
            continue;
        }
        const char symbol = typed_symbol(c);
        if (symbol == '\0' || key.size() == kRecoveryKeySymbols) {
            explicit_bzero(key.data(), key.size());
            return Result<std::string>::err(Error{kNotRecoveryKeyMessage});
        }
        key.push_back(symbol);
    }
    if (key.size() != kRecoveryKeySymbols) {
        explicit_bzero(key.data(), key.size());
        return Result<std::string>::err(Error{kNotRecoveryKeyMessage});
    }
    return Result<std::string>::ok(std::move(key));
}

bool is_password_allowed(std::string_view password) {
    // Fewer bytes than characters asked cannot hold them; g_utf8_validate_len() refuses a NUL
    // byte within the length it is given.
    return password.size() >= kPasswordLeastCharacters && password.size() <= kPasswordMostBytes &&
           g_utf8_validate_len(password.data(), password.size(), nullptr) &&
           g_utf8_strlen(password.data(), static_cast<gssize>(password.size())) >=
               kPasswordLeastCharacters;
}

} // namespace madder
