// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of a recovery copy against its file on disk: the copy's pane label, the request, and the
// request run through the comparison job on real files.

#include "core/diff_recovered.h"

#include <gtest/gtest.h>

#include <glib.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace {

using vermilion::compare_sides;
using vermilion::DiffLimits;
using vermilion::DiffReport;
using vermilion::DiffRequest;
using vermilion::LineEnding;
using vermilion::read_sides;
using vermilion::recovered_label;
using vermilion::recovered_request;
using vermilion::RecoveryHeader;
using vermilion::ReportKind;
using vermilion::SourceKind;
using vermilion::TextEncoding;

// The header of a copy of a file; the request takes only its format and mixed flag.
RecoveryHeader file_header() {
    RecoveryHeader header;
    header.uri = "file:///elsewhere/now.txt";
    header.copied_us = 1794452733554000;
    header.file_mtime_us = 1794450001123456;
    return header;
}

DiffReport run(const DiffRequest& request) {
    return compare_sides(read_sides(request, {}), {});
}

TEST(DiffRecovered, TheLabelNamesTheCopyThenItsName) {
    EXPECT_EQ(recovered_label("main.cpp"), "Recovered copy: main.cpp");
    EXPECT_EQ(recovered_label(""), "Recovered copy: ");
    EXPECT_EQ(recovered_label("notes 2.txt"), "Recovered copy: notes 2.txt");
}

TEST(DiffRecovered, TheRequestPutsTheFileLeftAndTheCopyRight) {
    const DiffRequest request = recovered_request("/tmp/a.txt", file_header(), "one\ntwo\n", 1234);
    EXPECT_EQ(request.left.kind, SourceKind::File);
    EXPECT_EQ(request.left.path, "/tmp/a.txt");
    EXPECT_EQ(request.left.text, "");
    EXPECT_EQ(request.left.name, "the file on disk");
    EXPECT_EQ(request.left.place, "on disk");
    EXPECT_EQ(request.left.syntax_file, "/tmp/a.txt");
    EXPECT_EQ(request.right.kind, SourceKind::Text);
    EXPECT_EQ(request.right.path, "");
    EXPECT_EQ(request.right.text, "one\ntwo\n");
    EXPECT_EQ(request.right.name, "the recovered copy");
    EXPECT_EQ(request.right.place, "in the recovered copy");
    EXPECT_EQ(request.right.syntax_file, "/tmp/a.txt");
    EXPECT_EQ(request.long_line_limit, 1234u);
    EXPECT_EQ(request.limits.gap_cap, DiffLimits{}.gap_cap);
    EXPECT_EQ(request.limits.step_limit, DiffLimits{}.step_limit);
}

TEST(DiffRecovered, TheCopyKeepsTheFormatOfItsHeader) {
    RecoveryHeader header = file_header();
    header.format.encoding = TextEncoding::Utf16Le;
    header.format.bom = true;
    header.format.line_ending = LineEnding::CrLf;
    header.mixed_line_endings = true;
    const DiffRequest request = recovered_request("/tmp/a.txt", header, "x\n", 99);
    EXPECT_EQ(request.right.format.encoding, TextEncoding::Utf16Le);
    EXPECT_TRUE(request.right.format.bom);
    EXPECT_EQ(request.right.format.line_ending, LineEnding::CrLf);
    EXPECT_TRUE(request.right.mixed_line_endings);
    EXPECT_EQ(request.left.format.encoding, TextEncoding::Utf8);
    EXPECT_FALSE(request.left.mixed_line_endings);
}

// Each test gets its own empty folder, removed afterwards.
class DiffRecoveredFiles : public ::testing::Test {
protected:
    void SetUp() override {
        g_autofree char* made = g_dir_make_tmp("vermilion-diffrecovered-XXXXXX", nullptr);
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

TEST_F(DiffRecoveredFiles, AnEditedLineIsAChangeOnDiskAndInTheCopy) {
    const std::string path = put("a.txt", "one\ntwo\nthree\n");
    const DiffReport report =
        run(recovered_request(path, file_header(), "one\nTWO\nthree\n", 350000));
    ASSERT_EQ(report.kind, ReportKind::Different);
    EXPECT_EQ(report.message, "Change 1 of 1: line 2 on disk, line 2 in the recovered copy");
    EXPECT_EQ(report.left_text, "one\ntwo\nthree");
    EXPECT_EQ(report.right_text, "one\nTWO\nthree");
}

TEST_F(DiffRecoveredFiles, TheFormatsNameTheCopy) {
    const std::string path = put("a.txt", "one\ntwo\n");
    RecoveryHeader header = file_header();
    header.format.encoding = TextEncoding::Windows1252;
    header.format.line_ending = LineEnding::CrLf;
    const DiffReport report = run(recovered_request(path, header, "one\ntwo\n", 350000));
    ASSERT_EQ(report.kind, ReportKind::Identical);
    EXPECT_EQ(report.message, "The two texts are identical.");
    EXPECT_EQ(report.formats, "UTF-8, LF on disk; Windows-1252, CRLF in the recovered copy");
}

TEST_F(DiffRecoveredFiles, TheNewlineNoteNamesTheCopy) {
    const std::string path = put("a.txt", "one\ntwo\n");
    const DiffReport report = run(recovered_request(path, file_header(), "one\ntwo", 350000));
    ASSERT_EQ(report.kind, ReportKind::Different);
    EXPECT_EQ(report.newline_note, "No newline at the end of the recovered copy");
}

TEST_F(DiffRecoveredFiles, AFileGoneSinceIsMissing) {
    const std::string path = folder_ + "/gone.txt";
    const DiffReport report = run(recovered_request(path, file_header(), "text\n", 350000));
    ASSERT_EQ(report.kind, ReportKind::Problem);
    EXPECT_EQ(report.message, "Cannot compare: the file on disk is missing.");
}

TEST_F(DiffRecoveredFiles, TheLimitOfSettingsAppliesToTheCopy) {
    const std::string path = put("a.txt", "short\n");
    const DiffReport report = run(recovered_request(path, file_header(), "0123456789\n", 5));
    ASSERT_EQ(report.kind, ReportKind::Problem);
    EXPECT_EQ(report.message, "A line is too long to compare: the recovered copy has a line of 10 "
                              "characters, and the limit in Settings is 5.");
}

} // namespace
