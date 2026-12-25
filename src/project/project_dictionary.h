// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A project's dictionary (.madder/dictionary.txt): the words its people share, read and added
// to through the project's folder.

#pragma once

#include <string_view>

#include "core/spell_word_list.h"
#include "project/project_folder.h"
#include "project/result.h"

namespace madder {

// The words of the project's dictionary, kDictionaryName in `folder`, one per line as in any word
// list (core/spell_word_list.h), read within kWordListLimit. No file: an empty list. A file that
// is not read (a link, a folder, a FIFO, one over the limit) gives ProjectFolder's error, "Could
// not read PATH: REASON".
Result<vermilion::WordList> read_project_dictionary(const ProjectFolder& folder);

// Adds `word` to the project's dictionary: the file read again (a teammate's words may have come
// with a pull), the word put in its place and the list written anew as a shared file (committed
// with the project: permissions 0666 less the umask). Nothing is written when the list holds the
// word already, nor when the file is not read (a link at its name is never written through). Every
// error reads "Could not add WORD to PATH: REASON", and nothing is written then: "not a word" when
// `word` is not is_list_word(), the reason the file is not read, kWordListTooLarge when the list
// would grow past kWordListLimit, or the reason the write failed.
Status add_to_project_dictionary(const ProjectFolder& folder, std::string_view word);

} // namespace madder
