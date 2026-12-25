// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The errors about a path that cannot be read or written, and the reason taken out of one again.

#pragma once

#include <string>

#include "core/result.h"

namespace vermilion {

// "Could not read PATH: REASON" and "Could not write PATH: REASON".
Error read_error(const std::string& path, const std::string& reason);
Error write_error(const std::string& path, const std::string& reason);

// The REASON of a message that one of the two made for `path`, for a sentence that names the path
// itself; any other message as it is.
std::string path_error_reason(const std::string& path, const std::string& message);

} // namespace vermilion
