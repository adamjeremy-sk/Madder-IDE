// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// An encrypted project's recovery key, made from random bytes, shown once and read back as the
// person types it; and the rule a password must meet.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "core/hash_key.h"
#include "project/result.h"

namespace madder {

// A recovery key is kRecoveryKeyBytes random bytes (200 bits) written as kRecoveryKeySymbols
// symbols of Crockford's base32, which has no I, L, O or U.
inline constexpr std::size_t kRecoveryKeyBytes = 25;
inline constexpr std::size_t kRecoveryKeySymbols = 40;
inline constexpr std::string_view kRecoveryKeyAlphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";

// The message when typed text is not a recovery key.
inline constexpr const char* kNotRecoveryKeyMessage =
    "This is not a recovery key: it has 40 letters and digits, in 8 groups of 5.";

// A new recovery key in its plain form, the secret cryptsetup is given: kRecoveryKeySymbols symbols
// of kRecoveryKeyAlphabet, no dashes, from kRecoveryKeyBytes of the first of `sources` that gives
// them, the kernel's before the device's. When both fail, an error with kNoRandomReason
// (container_name.h): there is no weaker source. The random bytes are wiped once used.
Result<std::string> make_recovery_key(const vermilion::KeySources& sources);

// `key` (the plain form) as it is shown: 8 groups of 5 symbols joined by dashes.
std::string show_recovery_key(std::string_view key);

// The plain form of the recovery key the person typed in `typed`: white space and dashes are left
// out wherever they stand, lower case is read as upper case, O as 0, and I and L as 1. An error
// with kNotRecoveryKeyMessage when anything else is left (a U among it), or more or fewer than
// kRecoveryKeySymbols symbols.
Result<std::string> read_recovery_key(std::string_view typed);

// The rule of a password, and the message that gives it.
inline constexpr long kPasswordLeastCharacters = 15;
inline constexpr std::size_t kPasswordMostBytes = 512;
inline constexpr const char* kPasswordRuleMessage =
    "A password needs at least 15 characters, and at most 512 bytes of text.";

// Whether `password` meets the rule: valid UTF-8 with no NUL, at least kPasswordLeastCharacters
// characters (Unicode code points) and at most kPasswordMostBytes bytes. Nothing else is asked.
bool is_password_allowed(std::string_view password);

} // namespace madder
