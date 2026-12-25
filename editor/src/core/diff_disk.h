// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A document against its file on disk (Tools > Compare with Disk, the banner's Show diff): the pane
// labels, when the menu item is on, and the request of the comparison.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/diff_job.h"
#include "core/document_list.h"

namespace vermilion {

// "On disk: TITLE": the label of the left pane.
std::string disk_label(std::string_view title);

// "In the editor: TITLE": the label of the right pane.
std::string editor_label(std::string_view title);

// True when Tools > Compare with Disk is on for `record`: it has a file (it is not untitled) and
// its file is not marked deleted_on_disk. A read-only or an edited document counts like any other.
bool can_compare_with_disk(const DocumentRecord& record);

// The comparison of `text` (the document's text now, UTF-8 as the editor holds it) with the file
// at `path`. Left: kind File, `path`, kDiskName, kDiskPlace. Right: kind Text, `text`, the
// format and mixed_line_endings of `record`, kEditorName, kEditorPlace; its path stays empty.
// Both sides have `path` as their syntax_file. `long_line_limit` is the limit of Settings; the
// limits stay at their defaults.
DiffRequest disk_request(const std::string& path, const DocumentRecord& record, std::string text,
                         std::uint64_t long_line_limit);

} // namespace vermilion
