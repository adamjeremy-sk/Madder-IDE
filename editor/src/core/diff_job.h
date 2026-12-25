// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One comparison in two phases for a worker thread: reading both sides (the snapshot), then
// comparing them into the report that the diff window shows.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "core/diff_engine.h"
#include "core/diff_rows.h"
#include "core/diff_source.h"
#include "core/settings_keys.h"
#include "core/text_format.h"
#include "core/translate.h"

namespace vermilion {

// The names of the sides of the file on disk against the editor's text: in a sentence, and after
// line numbers.
inline constexpr const char* kDiskName = tr_later("the file on disk");
inline constexpr const char* kDiskPlace = tr_later("on disk");
inline constexpr const char* kEditorName = tr_later("the text in the editor");
inline constexpr const char* kEditorPlace = tr_later("in the editor");

// A file is read in blocks of this many bytes.
inline constexpr std::size_t kDiffReadBlock = 64 * 1024;

// The reason given for a path that is neither a regular file nor a folder (a pipe, a device).
inline constexpr const char* kNotRegularFile = tr_later("Not a regular file");

enum class SourceKind {
    File, // the bytes of the file at `path`, read by read_sides()
    Text, // `text`: a copy of what a document holds, taken on the main thread
};

// Where one side comes from, and how the window names it.
struct SideSource {
    SourceKind kind = SourceKind::Text;
    std::string path;                // File: the file to read
    std::string text;                // Text: UTF-8, as the editor gives it
    TextFormat format;               // Text: the document's format
    bool mixed_line_endings = false; // Text: the document's mixed flag
    std::string name;                // in the middle of a sentence: kDiskName, kEditorName, ...
    std::string place;               // after line numbers: kDiskPlace, kEditorPlace, ...
    // The file whose name gives the side's pane its syntax colouring (design item 17), or empty
    // for none (plain text). Only the diff window reads it; read_sides() does not.
    std::string syntax_file;
};

// Left is the file on disk (or the first file), right the text held (or the second file).
struct DiffRequest {
    SideSource left;
    SideSource right;
    // The places that a merge left open in the right text, for the left text `places_of`: when the
    // left side turns out to be another text, they say nothing about it and are not used.
    std::shared_ptr<const std::string> places_of;
    std::vector<DiffPlace> places;
    std::uint64_t long_line_limit = settings::kLongLineLimitDefault; // from Settings
    DiffLimits limits; // the program keeps the defaults; tests use small values
};

// Why a File side could not be read.
enum class ReadProblem {
    None,
    Missing, // nothing is at the path, or a part of the path on the way is not a folder
    Failed,  // a folder, not a regular file, or opening or reading failed
};

struct SnapshotSide {
    std::string name;  // the source's
    std::string place; // the source's
    ReadProblem read = ReadProblem::None;
    std::string reason; // Failed: the system's reason ("Is a directory") or kNotRegularFile
    DiffSide side;      // None: side_from_file() of the bytes read, or side_from_text()
};

// Both sides as read, with what compare_sides() needs from the request.
struct DiffSnapshot {
    bool cancelled = false; // set: everything else is left as default
    SnapshotSide left;
    SnapshotSide right;
    std::shared_ptr<const std::string> places_of; // these two are the request's
    std::vector<DiffPlace> places;
    std::uint64_t long_line_limit = settings::kLongLineLimitDefault;
    DiffLimits limits;
};

// Takes the left side, then the right side; blocks the calling thread. A File side is opened for
// reading (links are followed; opening never waits on a pipe) and must be a regular file. It is
// read in blocks of kDiffReadBlock bytes, and never more than kDiffMaxBytes + 1 bytes in all, so a
// larger file is TooLarge without being read whole; the bytes go to side_from_file(). A Text side
// goes to side_from_text() with its format and mixed flag. Names, places and both limits are
// copied from the request. `cancelled` (may be empty) is asked before each side and after every
// read that gave bytes; once it says true, the snapshot comes back at once with only `cancelled`
// set.
DiffSnapshot read_sides(const DiffRequest& request, const std::function<bool()>& cancelled);

// Whether the left side is the text that the places name, so that they say something about it.
bool places_hold(const DiffSnapshot& snapshot);

enum class ReportKind {
    Cancelled, // the job was stopped: nothing else is filled in
    Problem,   // a side cannot be compared: only `message` is filled in
    Identical, // the two texts are the same
    Different, // at least one change
};

// Characters `begin` to `end` of row `row` that differ from the row beside it.
struct RowMark {
    std::size_t row = 0;
    std::size_t begin = 0;
    std::size_t end = 0;
};

// The most marks of one report, and the most rows looked at for them: a text formatted anew has one
// for nearly every word, which would tell nobody anything and take GTK seconds.
inline constexpr std::size_t kMostRowMarks = 20000;

// What the diff window shows. Identical and Different set every field below. Each pane's
// text is its rows joined by LF, with no LF after the last row, so row r is line r of the pane:
// a row shows its line of that side without the LF; a filler (no line on that side) is an empty
// line; a Marker row shows fold_marker_text() of its fold's hidden rows, in both panes.
struct DiffReport {
    ReportKind kind = ReportKind::Cancelled;
    // Problem: why; Identical: identical_message(); Different: change_status() of the first
    // change.
    std::string message;
    std::string formats; // formats_text() of the two sides, with their places
    DiffLayout layout;   // diff_layout() of the blocks
    std::string left_text;
    std::string right_text;
    std::string left_place; // the snapshot's places, for change_text() of the other changes
    std::string right_place;
    // Different: when exactly one side's text is not empty and does not end with an LF,
    // no_newline_note() of that side's name; otherwise empty.
    std::string newline_note;
    // Different: the words that differ (core/changed_words.h) in each Changed row, in row order, up
    // to kMostRowMarks.
    std::vector<RowMark> left_marks;
    std::vector<RowMark> right_marks;
};

// Compares the two sides of `snapshot`. A cancelled snapshot gives a Cancelled report. Then the
// first problem decides, left before right, and on each side a read problem before a limit:
// Missing gives missing_message(name), Failed read_error_message(name, reason), a SideProblem
// side_problem_message(side, name, long_line_limit). Otherwise diff_texts() compares the two
// texts with the snapshot's limits and `cancelled` (may be empty; nothing else asks it); when it
// is cancelled the report is Cancelled. Otherwise the report is Identical when the texts are the
// same, else Different. The places count as such (diff_around(), DiffChange::place) only when the
// left text is `places_of`.
DiffReport compare_sides(const DiffSnapshot& snapshot, const std::function<bool()>& cancelled);

// The status line text of change `index` (from 0) of `report`: change_text() of its layout and
// places, then, for the last change when `newline_note` is not empty, ". " and the note. Empty
// when `index` is not below the number of changes.
// A change that is an open place counts among those: "Undecided 1 of 2: line 6 on disk, ...".
std::string change_status(const DiffReport& report, std::size_t index);

// The changes that Next and Previous Change step through: the open places while there are any, else
// every change; in order.
std::vector<std::size_t> changes_to_visit(const DiffLayout& layout);

} // namespace vermilion
