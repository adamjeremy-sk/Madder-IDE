// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A document as it is printed: a copy of its text, in the colours for white paper.

#pragma once

#include <gtksourceview/gtksource.h>

#include <cstddef>
#include <memory>
#include <string>
#include <unordered_map>

#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

using AttrListPtr = std::unique_ptr<PangoAttrList, decltype(&pango_attr_list_unref)>;

// The part of a document to print: characters `begin` to `end`, and the lines they are in, from 0.
struct PrintPart {
    int begin = 0;
    int end = 0;
    int first_line = 0;
    int last_line = 0;

    std::size_t lines() const { return static_cast<std::size_t>(last_line - first_line + 1); }
};

// Made when the person asks to print, so what is printed is the text of that moment, whatever
// happens to the document while a dialog or the preview is open. The copy has the document's
// language and always the light scheme: the pale colours of the dark one are hard to read on paper.
// Main loop only.
class PrintText {
public:
    // Copies the text of `document` and remembers what is selected in it.
    explicit PrintText(GtkSourceBuffer* document);

    PrintText(const PrintText&) = delete;
    PrintText& operator=(const PrintText&) = delete;

    bool has_selection() const { return selection_begin_ < selection_end_; }

    // All of the text, or what was selected. Each has at least one line; the empty line after the
    // last line end is none of them.
    PrintPart all() const;
    PrintPart selection() const { return part(selection_begin_, selection_end_); }

    // The text of line `index` of a part (from 0), as UTF-8 without its line end: as much of the
    // line as is in the part.
    std::string line(const PrintPart& part, std::size_t index) const;

    // Works out the colours of `count` lines from `index` on. GtkSourceView colours a text from
    // its start, so call this for the lines in their order.
    void colour_lines(const PrintPart& part, std::size_t index, std::size_t count);

    // The colours, the weight and the slant of the bytes `begin` to `end` of line(part, index), for
    // a layout of those bytes. Full reference.
    AttrListPtr attributes(const PrintPart& part, std::size_t index, std::size_t begin,
                           std::size_t end);

private:
    // What a tag of the scheme changes; the pointers' memory is the attributes'.
    struct Look {
        bool coloured = false;
        GdkRGBA colour{};
        int weight = 0; // 0: unchanged
        PangoStyle style = PANGO_STYLE_NORMAL;
        bool underlined = false;
        bool struck = false;
    };
    const Look& look_of(GtkTextTag* tag);
    PrintPart part(int begin, int end) const;
    void line_bounds(const PrintPart& part, std::size_t index, GtkTextIter* begin,
                     GtkTextIter* end) const;
    void add_run(PangoAttrList* list, const GtkTextIter& at, std::size_t begin, std::size_t end);

    gtkx::ObjectPtr<GtkSourceBuffer> copy_; // full reference
    int selection_begin_ = 0;               // character offsets
    int selection_end_ = 0;
    std::unordered_map<GtkTextTag*, Look> looks_;
};

} // namespace vermilion::ui
