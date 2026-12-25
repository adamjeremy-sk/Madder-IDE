// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the quick compares' sides and labels, run through the comparison job (LB-41).

#include "core/quick_compare.h"

#include <gtest/gtest.h>

#include <string>

#include "core/diff_job.h"
#include "core/document_list.h"
#include "core/text_format.h"

namespace {

using vermilion::clipboard_request;
using vermilion::DiffReport;
using vermilion::DiffRequest;
using vermilion::DocumentRecord;
using vermilion::last_tab_request;
using vermilion::ReportKind;
using vermilion::SourceKind;

DocumentRecord record_of(const std::string& title, const std::string& path) {
    DocumentRecord record;
    record.id = 7;
    record.title = title;
    record.path = path;
    return record;
}

DiffReport run(const DiffRequest& request) {
    return vermilion::compare_sides(vermilion::read_sides(request, {}), {});
}

TEST(QuickCompare, TheLabels) {
    EXPECT_EQ(vermilion::last_tab_label("util.h"), "Last tab: util.h");
    EXPECT_EQ(vermilion::selection_label("main.cpp"), "Selection: main.cpp");
}

TEST(QuickCompare, RearviewDiffHasTheLastTabOnTheLeft) {
    DocumentRecord last = record_of("Untitled 1", "");
    last.format.line_ending = vermilion::LineEnding::CrLf;
    const DiffRequest request =
        last_tab_request(last, "one\n", record_of("a.cpp", "/tmp/a.cpp"), "two\n", 1000);
    EXPECT_EQ(request.left.kind, SourceKind::Text);
    EXPECT_EQ(request.left.text, "one\n");
    EXPECT_EQ(request.left.format.line_ending, vermilion::LineEnding::CrLf);
    EXPECT_EQ(request.left.name, "the text in the last tab");
    EXPECT_EQ(request.left.place, "in the last tab");
    EXPECT_EQ(request.left.syntax_file, "");
    EXPECT_EQ(request.right.text, "two\n");
    EXPECT_EQ(request.right.name, "the text in the editor");
    EXPECT_EQ(request.right.syntax_file, "/tmp/a.cpp");
    EXPECT_EQ(request.long_line_limit, 1000u);
    EXPECT_EQ(run(request).kind, ReportKind::Different);
}

// Text copied from another program can have CR LF line endings: that is no difference.
TEST(QuickCompare, TheClipboardsLineEndingsAreNoDifference) {
    const DiffRequest request = clipboard_request(
        "one\r\ntwo\r\n", record_of("a.cpp", "/tmp/a.cpp"), "one\ntwo\n", false, 1000);
    EXPECT_EQ(request.left.name, "the text on the clipboard");
    EXPECT_EQ(request.left.syntax_file, "/tmp/a.cpp");
    EXPECT_EQ(request.right.name, "the text in the editor");
    EXPECT_EQ(run(request).kind, ReportKind::Identical);
}

TEST(QuickCompare, ASelectionIsNamedSo) {
    const DiffRequest request =
        clipboard_request("one", record_of("a.cpp", "/tmp/a.cpp"), "two", true, 1000);
    EXPECT_EQ(request.right.name, "the selected text");
    EXPECT_EQ(request.right.place, "in the selection");
    EXPECT_EQ(run(request).kind, ReportKind::Different);
}

} // namespace
