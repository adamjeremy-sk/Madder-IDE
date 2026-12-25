// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A name in the curly quotes that the English messages have around it.

#pragma once

#include <string>

namespace vermilion_test {

inline std::string quoted(const std::string& name) {
    return "\u201c" + name + "\u201d";
}

} // namespace vermilion_test
