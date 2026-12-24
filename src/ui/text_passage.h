// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The passage that was selected in a text, which follows the edits made in it (LB-41).

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <string>

#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

// Two marks round the text that was selected when it was made, so that Compare with Clipboard can
// compare the same passage again after the selection is gone and the text was edited. Text typed at
// either end belongs to it. It keeps the buffer alive. Main loop only.
class TextPassage {
public:
    // Marks the selection of `buffer` (borrowed); without one, the passage is the whole text.
    explicit TextPassage(GtkTextBuffer* buffer);
    ~TextPassage();

    TextPassage(const TextPassage&) = delete;
    TextPassage& operator=(const TextPassage&) = delete;

    // True when it marks a selection, false when it is the whole text.
    bool selection() const { return start_ != nullptr; }

    // Where it begins, in characters of the whole text.
    std::size_t start() const;

    // The passage as it is now, in UTF-8.
    std::string text() const;

private:
    gtkx::ObjectPtr<GtkTextBuffer> buffer_;
    GtkTextMark* start_ = nullptr; // borrowed; the buffer owns it until the destructor
    GtkTextMark* end_ = nullptr;   // borrowed, as start_
};

} // namespace vermilion::ui
