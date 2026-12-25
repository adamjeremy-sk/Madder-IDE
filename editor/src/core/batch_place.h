// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The place of a file that opens after its neighbours: among the tabs, and on the kept list
// (LB-31).

#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace vermilion {

// Where `path`, a file of `batch` (files asked for together, in tab order), goes among `tabs`, the
// paths of the tabs in order (empty for an untitled one): right after the nearest file before it in
// the batch that is there, else right before the nearest one after it, else at the end.
std::size_t batch_place(const std::vector<std::string>& tabs, const std::vector<std::string>& batch,
                        const std::string& path);

} // namespace vermilion
