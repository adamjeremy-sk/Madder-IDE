// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The Tools commands of spell checking on one document: the next or previous misspelt word.

#pragma once

#include <gtk/gtk.h>

#include "core/translate.h"
#include "ui/spell_adapter.h"

namespace vermilion::ui {

// The status line when there is no misspelt word to go to.
inline constexpr const char* kNoMisspeltWords = tr_later("No misspelt words");

// Tools > Next Misspelt Word (F7) and Previous (Shift+F7) in `view` (the page's view, whose
// buffer `adapter` checks): the next misspelt word after the cursor (or before it), round the
// ends of the text, is selected with the cursor at its far end (its end going forward, its start
// going back, so the next press goes on from there) and scrolled into view. False, and nothing
// changes, when there is none.
bool select_misspelt(GtkTextView* view, const SpellAdapter& adapter, bool forward);

} // namespace vermilion::ui
