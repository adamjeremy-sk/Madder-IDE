// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a document against its file on disk: the pane labels, when Compare with Disk is on, the
// request, and the request run through the comparison job on real files.

#include "core/diff_disk.h"

#include <gtest/gtest.h>

#include <glib.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace {

using vermilion::can_compare_with_disk;
using vermilion::compare_sides;
using vermilion::DiffLimits;
using vermilion::DiffReport;
using vermilion::DiffRequest;
using vermilion::disk_label;
using vermilion::disk_request;
using vermilion::DocumentRecord;
using vermilion::editor_label;
using vermilion::LineEnding;
using vermilion::read_sides;
using vermilion::ReportKind;
using vermilion::SourceKind;
using vermilion::TextEncoding;

// A clean document with a file.
DocumentRecord file_record(const std::string& path) {
    DocumentRecord record;
    record.id = 7;
    record.title = "a.txt";
    record.path = path;
    return record;
}

DiffReport run(const DiffRequest& request) {
    return compare_sides(read_sides(request, {}), {});
}

TEST(DiffDisk, TheLabelsNameTheSideThenTheTitle) {
    EXPECT_EQ(disk_label("main.cpp"), "On disk: main.cpp");
    EXPECT_EQ(editor_label("main.cpp"), "In the editor: main.cpp");
    EXPECT_EQ(disk_label(""), "On disk: ");
    EXPECT_EQ(editor_label("notes 2.txt"), "In the editor: notes 2.txt");
}

TEST(DiffDisk, CompareWithDiskNeedsAFileThatIsThere) {
    DocumentRecord untitled;
    untitled.title = "Untitled 1";
    untitled.untitled_number = 1;
    EXPECT_FALSE(can_compare_with_disk(untitled));
    DocumentRecord record = file_record("/tmp/a.txt");
    EXPECT_TRUE(can_compare_with_disk(record));
    record.modified = true;
    record.read_only = true;
    EXPECT_TRUE(can_compare_with_disk(record)) << "edited and read-only count like any other";
    record.deleted_on_disk = true;
    EXPECT_FALSE(can_compare_with_disk(record));
}

TEST(DiffDisk, TheRequestPutsTheFileLeftAndTheTextRight) {
    const DocumentRecord record = file_record("/elsewhere/now.txt");
    const DiffRequest request = disk_request("/tmp/a.txt", record, "one\ntwo\n", 1234);
    EXPECT_EQ(request.left.kind, SourceKind::File);
    EXPECT_EQ(request.left.path, "/tmp/a.txt");
    EXPECT_EQ(request.left.text, "");
    EXPECT_EQ(request.left.name, "the file on disk");
    EXPECT_EQ(request.left.place, "on disk");
    EXPECT_EQ(request.left.syntax_file, "/tmp/a.txt");
    EXPECT_EQ(request.right.kind, SourceKind::Text);
    EXPECT_EQ(request.right.path, "");
    EXPECT_EQ(request.right.text, "one\ntwo\n");
    EXPECT_EQ(request.right.name, "the text in the editor");
    EXPECT_EQ(request.right.place, "in the editor");
    EXPECT_EQ(request.right.syntax_file, "/tmp/a.txt");
    EXPECT_EQ(request.long_line_limit, 1234u);
    EXPECT_EQ(request.limits.gap_cap, DiffLimits{}.gap_cap);
    EXPECT_EQ(request.limits.step_limit, DiffLimits{}.step_limit);
}

TEST(DiffDisk, TheTextKeepsTheFormatOfTheDocument) {
    DocumentRecord record = file_record("/tmp/a.txt");
    record.format.encoding = TextEncoding::Utf16Le;
    record.format.bom = true;
    record.format.line_ending = LineEnding::CrLf;
    record.mixed_line_endings = true;
    const DiffRequest request = disk_request("/tmp/a.txt", record, "x\n", 99);
    EXPECT_EQ(request.right.format.encoding, TextEncoding::Utf16Le);
    EXPECT_TRUE(request.right.format.bom);
    EXPECT_EQ(request.right.format.line_ending, LineEnding::CrLf);
    EXPECT_TRUE(request.right.mixed_line_endings);
    EXPECT_EQ(request.left.format.encoding, TextEncoding::Utf8);
    EXPECT_FALSE(request.left.mixed_line_endings);
}

// Each test gets its own empty folder, removed afterwards.
class DiffDiskFiles : public ::testing::Test {
protected:
    void SetUp() override {
        g_autofree char* made = g_dir_make_tmp("vermilion-diffdisk-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        folder_ = made;
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(folder_, ec);
    }

    std::string put(const std::string& name, const std::string& bytes) const {
        const std::string path = folder_ + "/" + name;
        std::ofstream out(path, std::ios::binary);
        out << bytes;
        return path;
    }

    std::string folder_;
};

TEST_F(DiffDiskFiles, AnEditedLineIsAChangeOnDiskAndInTheEditor) {
    const std::string path = put("a.txt", "one\ntwo\nthree\n");
    const DiffReport report =
        run(disk_request(path, file_record(path), "one\nTWO\nthree\n", 350000));
    ASSERT_EQ(report.kind, ReportKind::Different);
    EXPECT_EQ(report.message, "Change 1 of 1: line 2 on disk, line 2 in the editor");
    EXPECT_EQ(report.left_text, "one\ntwo\nthree");
    EXPECT_EQ(report.right_text, "one\nTWO\nthree");
}

TEST_F(DiffDiskFiles, TheSameTextWithTheSameLineEndingsIsIdentical) {
    const std::string path = put("a.txt", "one\r\ntwo\r\n");
    DocumentRecord record = file_record(path);
    record.format.line_ending = LineEnding::CrLf;
    const DiffReport report = run(disk_request(path, record, "one\ntwo\n", 350000));
    ASSERT_EQ(report.kind, ReportKind::Identical);
    EXPECT_EQ(report.message, "The two texts are identical.");
    EXPECT_EQ(report.formats, "UTF-8, CRLF on both sides");
}

TEST_F(DiffDiskFiles, AnotherLineEndingIsNamedButNotADifference) {
    const std::string path = put("a.txt", "one\r\ntwo\r\n");
    const DiffReport report = run(disk_request(path, file_record(path), "one\ntwo\n", 350000));
    ASSERT_EQ(report.kind, ReportKind::Identical);
    EXPECT_EQ(report.formats, "UTF-8, CRLF on disk; UTF-8, LF in the editor");
}

TEST_F(DiffDiskFiles, AFileGoneSinceIsMissing) {
    const std::string path = folder_ + "/gone.txt";
    const DiffReport report = run(disk_request(path, file_record(path), "text\n", 350000));
    ASSERT_EQ(report.kind, ReportKind::Problem);
    EXPECT_EQ(report.message, "Cannot compare: the file on disk is missing.");
}

TEST_F(DiffDiskFiles, TheLimitOfSettingsAppliesToTheFile) {
    const std::string path = put("a.txt", "0123456789\n");
    const DiffReport report = run(disk_request(path, file_record(path), "short\n", 5));
    ASSERT_EQ(report.kind, ReportKind::Problem);
    EXPECT_EQ(report.message, "A line is too long to compare: the file on disk has a line of 10 "
                              "characters, and the limit in Settings is 5.");
}

} // namespace
