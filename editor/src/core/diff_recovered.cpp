// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A recovery copy against its file on disk: the copy's pane label, its side's names, the request.

#include "core/diff_recovered.h"

#include <utility>

#include "core/translate.h"

namespace vermilion {

std::string recovered_label(std::string_view name) {
    return fill(tr("Recovered copy: {title}"), {{"title", std::string(name)}});
}

DiffRequest recovered_request(const std::string& path, const RecoveryHeader& header,
                              std::string text, std::uint64_t long_line_limit) {
    DiffRequest request;
    request.left.kind = SourceKind::File;
    request.left.path = path;
    request.left.name = tr(kDiskName);
    request.left.place = tr(kDiskPlace);
    request.left.syntax_file = path;
    request.right.kind = SourceKind::Text;
    request.right.text = std::move(text);
    request.right.format = header.format;
    request.right.mixed_line_endings = header.mixed_line_endings;
    request.right.name = tr(kRecoveredName);
    request.right.place = tr(kRecoveredPlace);
    request.right.syntax_file = path;
    request.long_line_limit = long_line_limit;
    return request;
}

} // namespace vermilion
