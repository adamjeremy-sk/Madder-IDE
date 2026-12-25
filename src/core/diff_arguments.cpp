// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The launch `vermilion --diff FILE1 FILE2`: the checks of its two files, the names, the request.

#include "core/diff_arguments.h"

#include <utility>

#include "core/editor_program.h"
#include "core/encrypted_messages.h"
#include "core/translate.h"

namespace vermilion {

namespace {

// Why `argument` cannot be compared, or an empty text when it can.
std::string refusal(const ArgumentFile& argument, const std::optional<PathLook>& found) {
    if (!argument.path.has_value()) {
        return not_local_message(argument.name);
    }
    const PathLook look = found.value_or(PathLook{});
    if (look.place) {
        return encrypted_file_message(argument.name, look.place->digits);
    }
    switch (look.kind) {
    case PathKind::Missing:
        return missing_no_terminal_message(argument.name);
    case PathKind::Directory:
        return directory_message(argument.name);
    case PathKind::Other:
        return not_regular_message(argument.name);
    case PathKind::File:
        break;
    }
    return std::string();
}

// One side of the comparison: the file at its path, named by its name as typed.
SideSource file_side(const DiffFile& file) {
    SideSource side;
    side.kind = SourceKind::File;
    side.path = file.path;
    side.name = quoted_file_name(file.name);
    side.place = file_place(file.name);
    side.syntax_file = file.path;
    return side;
}

} // namespace

std::string diff_usage_message() {
    return fill(
        tr("{option} needs exactly two files: {usage}"),
        {{"option", "--diff"}, {"usage", program().command + " --diff " + tr("FILE1 FILE2")}});
}

DiffFiles make_diff_files(const std::vector<ArgumentFile>& files,
                          const std::vector<std::optional<PathLook>>& looks) {
    DiffFiles result;
    if (files.size() != 2) {
        result.messages.push_back(diff_usage_message());
        return result;
    }
    for (std::size_t i = 0; i < files.size(); ++i) {
        std::string message = refusal(files[i], i < looks.size() ? looks[i] : std::nullopt);
        if (!message.empty()) {
            result.messages.push_back(std::move(message));
        }
    }
    if (result.messages.empty()) {
        result.left = DiffFile{files[0].name, *files[0].path};
        result.right = DiffFile{files[1].name, *files[1].path};
    }
    return result;
}

std::string quoted_file_name(std::string_view name) {
    std::string result("'");
    result += name;
    result += "'";
    return result;
}

std::string file_place(std::string_view name) {
    return fill(tr("in {file}"), {{"file", quoted_file_name(name)}});
}

DiffRequest files_request(const DiffFiles& files, std::uint64_t long_line_limit) {
    DiffRequest request;
    request.left = file_side(files.left);
    request.right = file_side(files.right);
    request.long_line_limit = long_line_limit;
    return request;
}

} // namespace vermilion
