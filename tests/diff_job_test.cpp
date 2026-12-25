// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the comparison job: reading the two sides into a snapshot, the cancel questions, the
// first problem, and the report with its pane texts.

#include "core/diff_job.h"

#include <gtest/gtest.h>

#include <glib.h>
#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <string>
#include <system_error>

namespace {

using vermilion::compare_sides;
using vermilion::DiffReport;
using vermilion::DiffRequest;
using vermilion::DiffSnapshot;
using vermilion::kDiffMaxBytes;
using vermilion::kDiffReadBlock;
using vermilion::LineEnding;
using vermilion::read_sides;
using vermilion::ReadProblem;
using vermilion::ReportKind;
using vermilion::SideProblem;
using vermilion::SideSource;
using vermilion::SourceKind;
using vermilion::TextEncoding;

SideSource disk(const std::string& path) {
    SideSource source;
    source.kind = SourceKind::File;
    source.path = path;
    source.name = std::string(vermilion::kDiskName);
    source.place = std::string(vermilion::kDiskPlace);
    return source;
}

SideSource editor(const std::string& text) {
    SideSource source;
    source.kind = SourceKind::Text;
    source.text = text;
    source.name = std::string(vermilion::kEditorName);
    source.place = std::string(vermilion::kEditorPlace);
    return source;
}

DiffRequest request(const SideSource& left, const SideSource& right) {
    DiffRequest out;
    out.left = left;
    out.right = right;
    return out;
}

DiffReport compare(const DiffRequest& job) {
    return compare_sides(read_sides(job, {}), {});
}

// A cancel question that counts how often it is asked; from question `stop` on it says true
// (0: never).
struct Counter {
    int asked = 0;
    int stop = 0;
    std::function<bool()> question() {
        return [this]() {
            ++asked;
            return stop != 0 && asked >= stop;
        };
    }
};

// `count` copies of `line`.
std::string repeated(const std::string& line, std::size_t count) {
    std::string out;
    out.reserve(line.size() * count);
    for (std::size_t i = 0; i < count; ++i) {
        out += line;
    }
    return out;
}

// A file of two whole read blocks and one byte more.
std::string three_blocks() {
    return repeated("abcdefghijklmno\n", 2 * kDiffReadBlock / 16) + "x";
}

// Each test gets its own empty folder, removed afterwards.
class DiffJobFolder : public ::testing::Test {
protected:
    void SetUp() override {
        g_autofree char* made = g_dir_make_tmp("vermilion-diffjob-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        folder_ = made;
    }

    void TearDown() override {
        std::error_code ec;
        std::filesystem::remove_all(folder_, ec);
    }

    std::string path_of(const std::string& name) const { return folder_ + "/" + name; }

    std::string put(const std::string& name, const std::string& bytes) const {
        std::ofstream out(path_of(name), std::ios::binary);
        out << bytes;
        return path_of(name);
    }

    std::string folder_;
};

using DiffJobRead = DiffJobFolder;
using DiffJobCompare = DiffJobFolder;

TEST_F(DiffJobRead, BothSidesBecomeLfTextsWithTheirFormatsAndNames) {
    SideSource held = editor("one\r\ntwo\n");
    held.format.encoding = TextEncoding::Utf16Le;
    held.format.bom = true;
    held.mixed_line_endings = true;
    held.path = path_of("never-read.txt");
    DiffRequest job = request(disk(put("a.txt", "one\r\ntwo\r\n")), held);
    job.long_line_limit = 1234;
    job.limits.gap_cap = 7;
    job.limits.step_limit = 99;
    const DiffSnapshot snapshot = read_sides(job, {});
    ASSERT_FALSE(snapshot.cancelled);
    EXPECT_EQ(snapshot.left.read, ReadProblem::None);
    EXPECT_EQ(snapshot.left.side.text, "one\ntwo\n");
    EXPECT_EQ(snapshot.left.side.format.line_ending, LineEnding::CrLf);
    EXPECT_EQ(snapshot.left.name, "the file on disk");
    EXPECT_EQ(snapshot.left.place, "on disk");
    EXPECT_EQ(snapshot.right.read, ReadProblem::None);
    EXPECT_EQ(snapshot.right.side.text, "one\ntwo\n");
    EXPECT_EQ(snapshot.right.side.format.encoding, TextEncoding::Utf16Le);
    EXPECT_TRUE(snapshot.right.side.format.bom);
    EXPECT_TRUE(snapshot.right.side.mixed_line_endings);
    EXPECT_EQ(snapshot.right.name, "the text in the editor");
    EXPECT_EQ(snapshot.right.place, "in the editor");
    EXPECT_EQ(snapshot.long_line_limit, 1234u);
    EXPECT_EQ(snapshot.limits.gap_cap, 7u);
    EXPECT_EQ(snapshot.limits.step_limit, 99u);
}

TEST_F(DiffJobRead, AMissingPathIsMissing) {
    put("plain.txt", "x\n");
    for (const char* name : {"absent.txt", "plain.txt/inner.txt"}) {
        const DiffSnapshot snapshot = read_sides(request(disk(path_of(name)), editor("")), {});
        EXPECT_EQ(snapshot.left.read, ReadProblem::Missing) << name;
        EXPECT_EQ(snapshot.left.reason, "") << name;
        EXPECT_EQ(snapshot.left.side.text, "") << name;
    }
}

TEST_F(DiffJobRead, AFolderAndAPipeAreNotRead) {
    const DiffSnapshot folder = read_sides(request(disk(folder_), editor("")), {});
    EXPECT_EQ(folder.left.read, ReadProblem::Failed);
    EXPECT_EQ(folder.left.reason, g_strerror(EISDIR));
    EXPECT_EQ(compare_sides(folder, {}).message,
              std::string("Cannot compare: the file on disk could not be read: ") +
                  g_strerror(EISDIR));
    ASSERT_EQ(::mkfifo(path_of("pipe").c_str(), 0600), 0);
    const DiffSnapshot pipe = read_sides(request(disk(path_of("pipe")), editor("")), {});
    EXPECT_EQ(pipe.left.read, ReadProblem::Failed);
    EXPECT_EQ(pipe.left.reason, "Not a regular file");
}

TEST_F(DiffJobRead, AFileOfExactlyTheLimitIsReadWhole) {
    const std::string bytes = repeated("abcdefghijklmno\n", kDiffMaxBytes / 16);
    ASSERT_EQ(bytes.size(), kDiffMaxBytes);
    const DiffSnapshot snapshot = read_sides(request(disk(put("full.txt", bytes)), editor("")), {});
    EXPECT_EQ(snapshot.left.side.problem, SideProblem::None);
    EXPECT_EQ(snapshot.left.side.size, kDiffMaxBytes);
    EXPECT_EQ(snapshot.left.side.lines, kDiffMaxBytes / 16);
}

TEST_F(DiffJobRead, ALargerFileIsReadOnlyOneBytePastTheLimit) {
    const std::string path = put("huge.bin", "");
    std::error_code ec;
    std::filesystem::resize_file(path, 3 * kDiffMaxBytes, ec);
    ASSERT_FALSE(ec);
    const DiffSnapshot snapshot = read_sides(request(disk(path), editor("")), {});
    EXPECT_EQ(snapshot.left.read, ReadProblem::None);
    EXPECT_EQ(snapshot.left.side.problem, SideProblem::TooLarge);
    EXPECT_EQ(snapshot.left.side.size, kDiffMaxBytes + 1);
}

TEST_F(DiffJobRead, TheLongLineLimitReachesBothSides) {
    DiffRequest job = request(disk(put("long.txt", "abcd\n")), editor("abcd"));
    job.long_line_limit = 3;
    const DiffSnapshot snapshot = read_sides(job, {});
    EXPECT_EQ(snapshot.left.side.problem, SideProblem::LongLine);
    EXPECT_EQ(snapshot.right.side.problem, SideProblem::LongLine);
}

TEST_F(DiffJobRead, TheQuestionComesBeforeEachSideAndAfterEveryBlock) {
    const std::string bytes = three_blocks();
    const DiffRequest job = request(disk(put("three.txt", bytes)), editor("t"));
    Counter counter;
    const DiffSnapshot snapshot = read_sides(job, counter.question());
    EXPECT_FALSE(snapshot.cancelled);
    EXPECT_EQ(counter.asked, 5); // left, three blocks, right
    EXPECT_EQ(snapshot.left.side.size, bytes.size());
}

TEST_F(DiffJobRead, ACancelStopsAtOnceAndLeavesTheSnapshotEmpty) {
    const std::string path = put("three.txt", three_blocks());
    struct Case {
        SideSource left;
        SideSource right;
        int stop;
    };
    for (const Case& c : {Case{disk(path), editor("t"), 1}, Case{disk(path), editor("t"), 3},
                          Case{editor("t"), disk(path), 2}, Case{editor("t"), disk(path), 4}}) {
        Counter counter;
        counter.stop = c.stop;
        const DiffSnapshot snapshot = read_sides(request(c.left, c.right), counter.question());
        EXPECT_TRUE(snapshot.cancelled) << c.stop;
        EXPECT_EQ(counter.asked, c.stop);
        EXPECT_EQ(snapshot.left.name, "");
        EXPECT_EQ(snapshot.left.side.text, "");
        EXPECT_EQ(snapshot.right.name, "");
        EXPECT_EQ(snapshot.right.side.text, "");
    }
}

TEST_F(DiffJobCompare, TwoTextsGiveTheirRowsAndTheFirstChange) {
    const DiffReport report =
        compare(request(disk(put("a.txt", "a\nb\nc\n")), editor("a\nB\nc\nd\n")));
    ASSERT_EQ(report.kind, ReportKind::Different);
    EXPECT_EQ(report.message, "Change 1 of 2: line 2 on disk, line 2 in the editor");
    EXPECT_EQ(report.formats, "UTF-8, LF on both sides");
    EXPECT_EQ(report.layout.rows.size(), 4u);
    EXPECT_EQ(report.left_text, "a\nb\nc\n");
    EXPECT_EQ(report.right_text, "a\nB\nc\nd");
    EXPECT_EQ(report.left_place, "on disk");
    EXPECT_EQ(report.right_place, "in the editor");
    EXPECT_EQ(vermilion::change_text(report.layout, 1, report.left_place, report.right_place),
              "Change 2 of 2: no lines on disk, line 4 in the editor");
}

TEST_F(DiffJobCompare, IdenticalTextsShowTheirLinesAndSaySo) {
    const DiffReport report = compare(request(disk(put("a.txt", "x\ny\n")), editor("x\ny\n")));
    ASSERT_EQ(report.kind, ReportKind::Identical);
    EXPECT_EQ(report.message, "The two texts are identical.");
    EXPECT_EQ(report.formats, "UTF-8, LF on both sides");
    EXPECT_TRUE(report.layout.changes.empty());
    EXPECT_EQ(report.left_text, "x\ny");
    EXPECT_EQ(report.right_text, "x\ny");
    const DiffReport endings = compare(request(disk(put("b.txt", "x\r\ny\r\n")), editor("x\ny\n")));
    EXPECT_EQ(endings.kind, ReportKind::Identical);
    EXPECT_EQ(endings.formats, "UTF-8, CRLF on disk; UTF-8, LF in the editor");
    const DiffReport empty = compare(request(disk(put("c.txt", "")), editor("")));
    EXPECT_EQ(empty.kind, ReportKind::Identical);
    EXPECT_TRUE(empty.layout.rows.empty());
    EXPECT_EQ(empty.left_text, "");
}

TEST_F(DiffJobCompare, AFillerIsAnEmptyLine) {
    const DiffReport removed = compare(request(disk(put("a.txt", "a\n")), editor("")));
    ASSERT_EQ(removed.kind, ReportKind::Different);
    EXPECT_EQ(removed.message, "Change 1 of 1: line 1 on disk, no lines in the editor");
    EXPECT_EQ(removed.layout.rows.size(), 1u);
    EXPECT_EQ(removed.left_text, "a");
    EXPECT_EQ(removed.right_text, "");
    const DiffReport added = compare(request(disk(put("b.txt", "")), editor("p\nq\n")));
    EXPECT_EQ(added.left_text, "\n");
    EXPECT_EQ(added.right_text, "p\nq");
}

TEST_F(DiffJobCompare, EachMarkerRowNamesItsOwnFoldInBothPanes) {
    std::string left;
    std::string right;
    std::string left_pane = "11 unchanged lines";
    std::string right_pane = "11 unchanged lines";
    for (int i = 0; i < 14; ++i) {
        left += "s" + std::to_string(i) + "\n";
        left_pane += "\ns" + std::to_string(i);
    }
    right = left + "y\n";
    left += "x\n";
    right_pane = left_pane + "\ny";
    left_pane += "\nx";
    for (int i = 0; i < 30; ++i) {
        const std::string line = "t" + std::to_string(i);
        left += line + "\n";
        right += line + "\n";
        const std::string row = (i == 3 ? "\n24 unchanged lines\n" : "\n") + line;
        left_pane += row;
        right_pane += row;
    }
    left += "p";
    right += "q";
    left_pane += "\np";
    right_pane += "\nq";
    const DiffReport report = compare(request(disk(put("a.txt", left)), editor(right)));
    ASSERT_EQ(report.kind, ReportKind::Different);
    ASSERT_EQ(report.layout.folds.size(), 2u);
    EXPECT_EQ(report.left_text, left_pane);
    EXPECT_EQ(report.right_text, right_pane);
    EXPECT_EQ(report.message, "Change 1 of 2: line 15 on disk, line 15 in the editor");
}

// The places are those of a merge with one text of the file: about another they say nothing.
TEST_F(DiffJobCompare, PlacesCountOnlyForTheTextTheyWereFoundWith) {
    const std::string file = "1\ntheirs\n3\nfour\n";
    DiffRequest job = request(disk(put("a.txt", file)), editor("1\nmine\n3\n4\n"));
    job.places_of = std::make_shared<const std::string>(file);
    job.places = {{1, 2, 1, 2}};
    const DiffReport report = compare(job);
    ASSERT_EQ(report.layout.changes.size(), 2u);
    EXPECT_EQ(report.layout.changes[0].place, 0u);
    EXPECT_EQ(report.layout.changes[1].place, vermilion::kNoPlace);
    EXPECT_EQ(report.message, "Undecided 1 of 1: line 2 on disk, line 2 in the editor");
    // Next and Previous Change go to the places as long as there are any.
    EXPECT_EQ(vermilion::changes_to_visit(report.layout), (std::vector<std::size_t>{0}));
    put("a.txt", file + "5\n");
    const DiffReport later = compare(job);
    ASSERT_EQ(later.layout.changes.size(), 2u);
    EXPECT_EQ(later.layout.changes[0].place, vermilion::kNoPlace);
    EXPECT_EQ(vermilion::changes_to_visit(later.layout), (std::vector<std::size_t>{0, 1}));
}

TEST_F(DiffJobCompare, TheWordsThatDifferAreMarkedInTheirRows) {
    const DiffReport report = compare(request(disk(put("a.txt", "one\nport = 80\nx\n")),
                                              editor("one\nport = 443\nnothing alike\n")));
    ASSERT_EQ(report.left_marks.size(), 1u);
    EXPECT_EQ(report.left_marks[0].row, 1u);
    EXPECT_EQ(report.left_marks[0].begin, 7u);
    EXPECT_EQ(report.left_marks[0].end, 9u);
    ASSERT_EQ(report.right_marks.size(), 1u);
    EXPECT_EQ(report.right_marks[0].end, 10u);
}

TEST_F(DiffJobCompare, TheFirstProblemDecidesAndTheReportHoldsOnlyItsMessage) {
    const std::string big(kDiffMaxBytes + 1, 'a');
    const DiffReport missing = compare(request(disk(path_of("absent.txt")), editor(big)));
    EXPECT_EQ(missing.kind, ReportKind::Problem);
    EXPECT_EQ(missing.message, "Cannot compare: the file on disk is missing.");
    EXPECT_EQ(missing.formats, "");
    EXPECT_TRUE(missing.layout.rows.empty());
    EXPECT_EQ(missing.left_text, "");
    EXPECT_EQ(missing.left_place, "");
    const DiffReport large = compare(request(disk(put("a.txt", "a\n")), editor(big)));
    EXPECT_EQ(large.kind, ReportKind::Problem);
    EXPECT_EQ(large.message, "Too large to compare: the text in the editor is over 10 MB.");
}

TEST_F(DiffJobCompare, ALimitOnTheLeftComesBeforeAReadProblemOnTheRight) {
    SideSource second = disk(path_of("absent.txt"));
    second.name = "\"absent.txt\"";
    DiffRequest job = request(disk(put("long.txt", "abcd\n")), second);
    job.long_line_limit = 3;
    const DiffReport report = compare(job);
    EXPECT_EQ(report.kind, ReportKind::Problem);
    EXPECT_EQ(report.message, "A line is too long to compare: the file on disk has a line of 4 "
                              "characters, and the limit in Settings is 3.");
    job.left = disk(put("short.txt", "ab\n"));
    EXPECT_EQ(compare(job).message, "Cannot compare: \"absent.txt\" is missing.");
}

TEST_F(DiffJobCompare, TheSnapshotsLimitsReachTheEngine) {
    DiffRequest job = request(disk(put("a.txt", "a\nb\nc\n")), editor("x\ny\nz\n"));
    job.limits.gap_cap = 1;
    const DiffReport report = compare(job);
    ASSERT_EQ(report.kind, ReportKind::Different);
    EXPECT_EQ(report.message, "Change 1 of 1: lines 1 to 3 on disk, lines 1 to 3 in the editor. "
                              "More than 10,000 lines differ here: shown as one replaced block");
}

TEST_F(DiffJobCompare, ACancelGivesAnEmptyCancelledReport) {
    DiffSnapshot stopped = read_sides(request(disk(put("a.txt", "a\n")), editor("b\n")), {});
    Counter engine;
    engine.stop = 1;
    const DiffReport cancelled = compare_sides(stopped, engine.question());
    EXPECT_EQ(cancelled.kind, ReportKind::Cancelled);
    EXPECT_GE(engine.asked, 1);
    EXPECT_EQ(cancelled.message, "");
    EXPECT_TRUE(cancelled.layout.rows.empty());
    EXPECT_EQ(cancelled.left_text, "");
    EXPECT_EQ(cancelled.left_place, "");
    stopped.cancelled = true;
    Counter never;
    EXPECT_EQ(compare_sides(stopped, never.question()).kind, ReportKind::Cancelled);
    EXPECT_EQ(never.asked, 0);
}

TEST_F(DiffJobCompare, OnlyTheEngineAsksTheQuestion) {
    Counter identical;
    identical.stop = 1;
    const DiffSnapshot same = read_sides(request(disk(put("a.txt", "a\n")), editor("a\n")), {});
    EXPECT_EQ(compare_sides(same, identical.question()).kind, ReportKind::Identical);
    EXPECT_EQ(identical.asked, 0);
    Counter problem;
    problem.stop = 1;
    const DiffSnapshot gone = read_sides(request(disk(path_of("absent.txt")), editor("")), {});
    EXPECT_EQ(compare_sides(gone, problem.question()).kind, ReportKind::Problem);
    EXPECT_EQ(problem.asked, 0);
}

TEST_F(DiffJobCompare, AMillionLinesFoldAroundOneChange) {
    std::string left;
    std::string right;
    left.reserve(7000000);
    right.reserve(7000000);
    for (int i = 0; i < 1000000; ++i) {
        const std::string line = std::to_string(i) + "\n";
        left += line;
        right += (i == 500000) ? std::string("changed\n") : line;
    }
    const DiffReport report = compare(request(disk(put("a.txt", left)), editor(right)));
    ASSERT_EQ(report.kind, ReportKind::Different);
    EXPECT_EQ(report.message, "Change 1 of 1: line 500,001 on disk, line 500,001 in the editor");
    ASSERT_EQ(report.layout.rows.size(), 1000002u);
    ASSERT_EQ(report.layout.folds.size(), 2u);
    for (const std::string* pane : {&report.left_text, &report.right_text}) {
        EXPECT_EQ(static_cast<std::size_t>(std::count(pane->begin(), pane->end(), '\n')),
                  report.layout.rows.size() - 1);
        EXPECT_EQ(pane->substr(0, 28), "499,997 unchanged lines\n0\n1\n");
        EXPECT_EQ(pane->substr(pane->size() - 7), "\n999999");
    }
    EXPECT_NE(report.left_text.find("\n499999\n500000\n500001\n"), std::string::npos);
    EXPECT_NE(report.right_text.find("\n499999\nchanged\n500001\n"), std::string::npos);
    EXPECT_NE(report.right_text.find("\n500003\n499,996 unchanged lines\n500004\n"),
              std::string::npos);
}

TEST_F(DiffJobCompare, TheOneSideEndingWithoutANewlineIsNamed) {
    const DiffReport report = compare(request(disk(put("a.txt", "a\nb\n")), editor("a\nb")));
    ASSERT_EQ(report.kind, ReportKind::Different);
    EXPECT_EQ(report.newline_note, "No newline at the end of the text in the editor");
    EXPECT_EQ(report.message, "Change 1 of 1: line 2 on disk, line 2 in the editor. No newline at "
                              "the end of the text in the editor");
    EXPECT_EQ(report.left_text, "a\nb");
    EXPECT_EQ(report.right_text, "a\nb");
    // The line endings are made LF first, so CR LF and a lone CR end a line too.
    const DiffReport left = compare(request(disk(put("b.txt", "a\r\nb")), editor("a\nb\n")));
    ASSERT_EQ(left.kind, ReportKind::Different);
    EXPECT_EQ(left.message, "Change 1 of 1: line 2 on disk, line 2 in the editor. No newline at "
                            "the end of the file on disk");
    EXPECT_EQ(compare(request(disk(put("c.txt", "a\rb\r")), editor("a\nb"))).newline_note,
              "No newline at the end of the text in the editor");
    const DiffReport added = compare(request(disk(put("d.txt", "")), editor("b")));
    EXPECT_EQ(added.message, "Change 1 of 1: no lines on disk, line 1 in the editor. No newline at "
                             "the end of the text in the editor");
}

TEST_F(DiffJobCompare, NoNoteWhenBothSidesEndAlikeNorForAnEmptySide) {
    const DiffReport open = compare(request(disk(put("a.txt", "a\nx")), editor("a\ny")));
    ASSERT_EQ(open.kind, ReportKind::Different);
    EXPECT_EQ(open.newline_note, "");
    EXPECT_EQ(open.message, "Change 1 of 1: line 2 on disk, line 2 in the editor");
    const DiffReport closed = compare(request(disk(put("b.txt", "a\nx\n")), editor("a\ny\n")));
    EXPECT_EQ(closed.newline_note, "");
    EXPECT_EQ(closed.message, "Change 1 of 1: line 2 on disk, line 2 in the editor");
    const DiffReport empty = compare(request(disk(put("c.txt", "")), editor("\n")));
    ASSERT_EQ(empty.kind, ReportKind::Different);
    EXPECT_EQ(empty.newline_note, "");
    EXPECT_EQ(empty.message, "Change 1 of 1: no lines on disk, line 1 in the editor");
    const DiffReport same = compare(request(disk(put("d.txt", "a\nb")), editor("a\nb")));
    EXPECT_EQ(same.kind, ReportKind::Identical);
    EXPECT_EQ(same.newline_note, "");
}

TEST_F(DiffJobCompare, OnlyTheLastChangeCarriesTheNoteAfterTheLimitNote) {
    const std::string middle = "m\nn\no\np\nq\nr\ns\nt\n";
    const DiffReport report =
        compare(request(disk(put("a.txt", "x\n" + middle + "b\n")), editor("y\n" + middle + "b")));
    ASSERT_EQ(report.layout.changes.size(), 2u);
    EXPECT_EQ(report.message, "Change 1 of 2: line 1 on disk, line 1 in the editor");
    EXPECT_EQ(vermilion::change_status(report, 0), report.message);
    EXPECT_EQ(vermilion::change_status(report, 1),
              "Change 2 of 2: line 10 on disk, line 10 in the editor. No newline at the end of the "
              "text in the editor");
    EXPECT_EQ(vermilion::change_status(report, 2), "");
    DiffRequest job = request(disk(put("b.txt", "a\nb\nc\n")), editor("x\ny\nz"));
    job.limits.gap_cap = 1;
    EXPECT_EQ(compare(job).message,
              "Change 1 of 1: lines 1 to 3 on disk, lines 1 to 3 in the editor. More than 10,000 "
              "lines differ here: shown as one replaced block. No newline at the end of the text "
              "in the editor");
}

} // namespace
