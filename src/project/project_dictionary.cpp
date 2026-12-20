// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The project's dictionary read and added to through ProjectFolder.

#include "project/project_dictionary.h"

#include <cstddef>
#include <string>

namespace vermilion {

namespace {

// `message` without its "Could not read PATH: " or "Could not write PATH: " at the start.
std::string reason_of(const std::string& message, const std::string& path) {
    for (const char* verb : {"Could not read ", "Could not write "}) {
        const std::string start = verb + path + ": ";
        if (message.compare(0, start.size(), start) == 0) {
            return message.substr(start.size());
        }
    }
    return message;
}

} // namespace

Result<WordList> read_project_dictionary(const ProjectFolder& folder) {
    const FolderBytes found =
        folder.read(kDictionaryName, static_cast<std::size_t>(kWordListLimit));
    if (found.state == FolderRead::Refused) {
        return Result<WordList>::err(Error{found.message});
    }
    return Result<WordList>::ok(WordList::parse(found.bytes)); // no bytes when Missing: empty
}

Status add_to_project_dictionary(const ProjectFolder& folder, std::string_view word) {
    const std::string path = folder.path_of(kDictionaryName);
    const std::string start = "Could not add " + std::string(word) + " to " + path + ": ";
    if (!is_list_word(word)) {
        return Status::err(Error{start + "not a word"});
    }
    Result<WordList> list = read_project_dictionary(folder);
    if (!list.is_ok()) {
        return Status::err(Error{start + reason_of(list.error().message, path)});
    }
    if (!list.value().add(word)) {
        return ok_status();
    }
    const std::string text = list.value().text();
    if (text.size() > kWordListLimit) {
        return Status::err(Error{start + kWordListTooLarge});
    }
    const Status written = folder.write(kDictionaryName, text, FolderWrite::Shared);
    if (!written.is_ok()) {
        return Status::err(Error{start + reason_of(written.error().message, path)});
    }
    return ok_status();
}

} // namespace vermilion
