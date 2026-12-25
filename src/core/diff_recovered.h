// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A recovery copy against its file on disk (the start-up question's Compare): the label of the
// copy's pane, the names of its side and the request of the comparison.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/diff_job.h"
#include "core/recovery_file.h"
#include "core/translate.h"

namespace vermilion {

// The names of the copy's side: in the middle of a sentence, and after line numbers.
inline constexpr const char* kRecoveredName = tr_later("the recovered copy");
inline constexpr const char* kRecoveredPlace = tr_later("in the recovered copy");

// "Recovered copy: NAME": the label of the right pane.
std::string recovered_label(std::string_view name);

// The comparison of a copy's `text` (UTF-8, as the copy holds it) with the file at `path`. Left:
// kind File, `path`, kDiskName, kDiskPlace. Right: kind Text, `text`, the format and
// mixed_line_endings of `header`, kRecoveredName, kRecoveredPlace; its path stays empty. Both
// sides have `path` as their syntax_file. `long_line_limit` is the limit of Settings; the limits
// stay at their defaults.
DiffRequest recovered_request(const std::string& path, const RecoveryHeader& header,
                              std::string text, std::uint64_t long_line_limit);

} // namespace vermilion
