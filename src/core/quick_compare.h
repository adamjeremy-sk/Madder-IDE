// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The quick compares of texts that need no file (LB-41): Rearview Diff, a document against the last
// tab, and Compare with Clipboard, a document or its selection against the clipboard's text.

#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "core/diff_job.h"
#include "core/document_list.h"

namespace vermilion {

// The names of the sides that only the quick compares have: in a sentence, and after line numbers.
inline constexpr std::string_view kLastTabName = "the text in the last tab";
inline constexpr std::string_view kLastTabPlace = "in the last tab";
inline constexpr std::string_view kClipboardName = "the text on the clipboard";
inline constexpr std::string_view kClipboardPlace = "on the clipboard";
inline constexpr std::string_view kSelectionName = "the selected text";
inline constexpr std::string_view kSelectionPlace = "in the selection";

// The label of the left pane while the clipboard is on it.
inline constexpr std::string_view kClipboardLabel = "On the clipboard";
// The status line when the clipboard holds no text (any more).
inline constexpr std::string_view kNoClipboardTextMessage =
    "Cannot compare: there is no text on the clipboard.";

// "Last tab: TITLE": the label of the left pane of Rearview Diff.
std::string last_tab_label(std::string_view title);

// "Selection: TITLE": the label of the right pane when a selection is compared.
std::string selection_label(std::string_view title);

// Rearview Diff. Left: `last_text`, the text of the last tab's document `last`; right: `text`, the
// text of the document `record`, which the person is in. Both are UTF-8 as the editor holds them,
// with the format and the mixed flag of their records; each side has its document's file as
// syntax_file (empty for an untitled one). `long_line_limit` is the limit of Settings.
DiffRequest last_tab_request(const DocumentRecord& last, std::string last_text,
                             const DocumentRecord& record, std::string text,
                             std::uint64_t long_line_limit);

// Compare with Clipboard. Left: `clipboard`, in UTF-8, whatever its line endings are; right:
// `text`, the whole text of the document `record` or, with `selection`, a passage of it, named so.
// Both sides have the format of `record`, since how a text is stored is no difference here, and its
// file as syntax_file.
DiffRequest clipboard_request(std::string clipboard, const DocumentRecord& record, std::string text,
                              bool selection, std::uint64_t long_line_limit);

} // namespace vermilion
