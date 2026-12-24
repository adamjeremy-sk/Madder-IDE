// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A document against its file on disk: the pane labels, the menu item's rule and the request.

#include "core/diff_disk.h"

#include <utility>

#include "core/translate.h"

namespace vermilion {

std::string disk_label(std::string_view title) {
    return fill(tr("On disk: {title}"), {{"title", std::string(title)}});
}

std::string editor_label(std::string_view title) {
    return fill(tr("In the editor: {title}"), {{"title", std::string(title)}});
}

bool can_compare_with_disk(const DocumentRecord& record) {
    return !record.path.empty() && !record.deleted_on_disk;
}

DiffRequest disk_request(const std::string& path, const DocumentRecord& record, std::string text,
                         std::uint64_t long_line_limit) {
    DiffRequest request;
    request.left.kind = SourceKind::File;
    request.left.path = path;
    request.left.name = tr(kDiskName);
    request.left.place = tr(kDiskPlace);
    request.left.syntax_file = path;
    request.right.kind = SourceKind::Text;
    request.right.text = std::move(text);
    request.right.format = record.format;
    request.right.mixed_line_endings = record.mixed_line_endings;
    request.right.name = tr(kEditorName);
    request.right.place = tr(kEditorPlace);
    request.right.syntax_file = path;
    request.long_line_limit = long_line_limit;
    return request;
}

} // namespace vermilion
