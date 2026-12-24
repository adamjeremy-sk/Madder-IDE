// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The language of the program's texts, chosen before the first one is needed.

#pragma once

#include <string>

namespace vermilion::ui {

// Where the translations of a program are that lies at `program` (its real path): "share/locale"
// beside the folder "bin" that it is in, wherever that was installed, or the folder of the build's
// own prefix when there is none.
std::string translations_folder(const std::string& program);

// Starts the translations (core/translate.h) in the language of settings.ini, or in the system's.
// Call it first of all: an option such as --help is answered before GTK starts.
void start_language();

} // namespace vermilion::ui
