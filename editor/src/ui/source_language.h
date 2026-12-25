// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The language (syntax colouring) of a text, guessed from the name of its file.

#pragma once

#include <gtksourceview/gtksource.h>

#include <string>

namespace vermilion::ui {

// The language that colours the text of `file` (a path or a bare name), for the editor and the
// diff panes alike (M2.6, amendment A16). The default language manager guesses it from the base
// name of `file` (g_path_get_basename) and the content type that GIO guesses from that name alone
// (g_content_type_guess with no data): the base name, because GtkSourceView matches a whole-name
// pattern such as "CMakeLists.txt" against the whole text it is given, and the content type,
// because some languages are found only by it ("Makefile"). Null (plain text) when nothing
// matches, and for an empty `file` without asking the manager, which logs a critical for an empty
// name. The result is borrowed: the language manager owns it. Needs no display. Main loop only.
GtkSourceLanguage* guess_source_language(const std::string& file);

} // namespace vermilion::ui
