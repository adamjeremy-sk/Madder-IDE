// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What GtkSourceView says about spell checking a buffer: the word rules of its language and the
// parts of it that may be checked.

#pragma once

#include <gtksourceview/gtksource.h>

#include <vector>

#include "core/spell_piece.h"
#include "core/spell_words.h"

namespace vermilion::ui {

// GtkSourceView's context class for text that is never spell checked: the code of a programming
// language (all but its comments and strings), and URLs and notes inside a comment, Markdown's
// code.
inline constexpr const char* kNoSpellCheckClass = "no-spell-check";

// The word rules for the buffer's language: Code for the languages of GtkSourceView's "Source" and
// "Script" sections, Text for every other section and for a buffer without a language.
SpellRules spell_rules_of(GtkSourceBuffer* buffer);

// Whether the buffer's text has context classes to read: it has a language and highlights it.
bool has_context_classes(GtkSourceBuffer* buffer);

// The parts of [start, end) that lack kNoSpellCheckClass, as character ranges counted from
// `start`, in order. With context classes (has_context_classes()) the buffer's highlighting must
// cover [start, end) (gtk_source_buffer_ensure_highlight); without them all of [start, end) is one
// range. Main thread only.
std::vector<CharRange> checked_regions(GtkSourceBuffer* buffer, const GtkTextIter& start,
                                       const GtkTextIter& end);

} // namespace vermilion::ui
