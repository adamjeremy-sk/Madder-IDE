// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A project's secret number: random, kept in the person's own state.ini and nowhere else. It makes
// the seal of the project's user.xml (user_seal.h), so that one someone else wrote is known.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

#include "core/hash_key.h"

namespace madder {

// The random bytes of a number; its text is two hexadecimal digits for each.
inline constexpr std::size_t kProjectTokenBytes = 16;

// A new number from the first of `sources` that gives its bytes, the kernel's before the device's,
// as 32 hexadecimal digits in lower case; nothing when both fail. There is no weaker source: a
// number someone can guess would let their user.xml pass for the person's own.
std::optional<std::string> make_project_token(const vermilion::KeySources& sources);

// Whether `text` has the form of a number: 32 hexadecimal digits in lower case.
bool is_project_token(std::string_view text);

} // namespace madder
