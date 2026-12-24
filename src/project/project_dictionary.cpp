// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The project's dictionary read and added to through ProjectFolder.

#include "project/project_dictionary.h"

#include <cstddef>
#include <string>

#include "core/path_error.h"
#include "core/translate.h"

namespace vermilion {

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
    const auto refused = [&path, word](const std::string& reason) {
        return Status::err(word_not_added(path, word, reason));
    };
    if (!is_list_word(word)) {
        return refused(tr("not a word"));
    }
    Result<WordList> list = read_project_dictionary(folder);
    if (!list.is_ok()) {
        return refused(path_error_reason(path, list.error().message));
    }
    if (!list.value().add(word)) {
        return ok_status();
    }
    const std::string text = list.value().text();
    if (text.size() > kWordListLimit) {
        return refused(tr(kWordListTooLarge));
    }
    const Status written = folder.write(kDictionaryName, text, FolderWrite::Shared);
    if (!written.is_ok()) {
        return refused(path_error_reason(path, written.error().message));
    }
    return ok_status();
}

} // namespace vermilion
