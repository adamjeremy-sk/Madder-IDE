// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the launch `vermilion --diff FILE1 FILE2`: the two files and their refusals, the names
// of their sides, and the request run through the comparison job on real files.

#include "core/diff_arguments.h"

#include <gtest/gtest.h>

#include <sys/stat.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "look_at_all.h"
#include "open_test_dir.h"

namespace {

using open_test::OpenTestDir;
using vermilion::ArgumentFile;
using vermilion::compare_sides;
using vermilion::diff_usage_message;
using vermilion::DiffFiles;
using vermilion::DiffLimits;
using vermilion::DiffReport;
using vermilion::DiffRequest;
using vermilion::file_place;
using vermilion::files_request;
using vermilion::make_diff_files;
using vermilion::quoted_file_name;
using vermilion::read_sides;
using vermilion::ReportKind;
using vermilion::SourceKind;
using Strings = std::vector<std::string>;

ArgumentFile arg(const std::string& name, const std::string& path) {
    return ArgumentFile{name, path};
}

// Both arguments have been looked at.
DiffFiles files_of(const std::vector<ArgumentFile>& arguments) {
    return make_diff_files(arguments, look_at_all(arguments));
}

DiffReport run(const DiffRequest& request) {
    return compare_sides(read_sides(request, {}), {});
}

// The tests of the files use their own empty folder (open_test_dir.h).
class DiffArgumentsFiles : public OpenTestDir {
protected:
    // Creates `name` holding exactly `bytes` and returns its path.
    std::string put(const std::string& name, const std::string& bytes) const {
        std::ofstream out(root_ / name, std::ios::binary);
        out << bytes;
        return path_of(name);
    }

    // make_diff_files() of `left` and `right`, both accepted.
    DiffFiles accepted(const std::string& left, const std::string& right) const {
        DiffFiles files = files_of({arg(left, path_of(left)), arg(right, path_of(right))});
        EXPECT_TRUE(files.messages.empty());
        return files;
    }
};

TEST(DiffArguments, TheOptionAndTheUsage) {
    EXPECT_EQ(vermilion::kDiffOption, "--diff");
    EXPECT_EQ(diff_usage_message(), "--diff needs exactly two files: vermilion --diff FILE1 FILE2");
}

TEST(DiffArguments, AFileIsNamedInQuotes) {
    EXPECT_EQ(quoted_file_name("a.txt"), "'a.txt'");
    EXPECT_EQ(quoted_file_name("old dir/a b.txt"), "'old dir/a b.txt'");
    EXPECT_EQ(quoted_file_name(""), "''");
    EXPECT_EQ(file_place("a.txt"), "in 'a.txt'");
    EXPECT_EQ(file_place("../b.txt"), "in '../b.txt'");
}

TEST(DiffArguments, ANameThatIsNotALocalFileIsRefused) {
    const ArgumentFile remote{"sftp://host/a.txt", std::nullopt};
    const DiffFiles files = files_of({remote, arg("b.txt", "/nowhere/b.txt")});
    EXPECT_EQ(files.messages,
              (Strings{"Cannot open sftp://host/a.txt: only files on this computer can be opened.",
                       "b.txt does not exist"}));
    EXPECT_TRUE(files.left.path.empty());
    EXPECT_TRUE(files.right.path.empty());
}

TEST_F(DiffArgumentsFiles, TwoFilesAreAcceptedInTheirOrder) {
    const std::string b = make_file("b.txt");
    const std::string a = make_file("a.txt");
    const DiffFiles files = files_of({arg("b.txt", b), arg("dir/../a.txt", a)});
    EXPECT_TRUE(files.messages.empty());
    EXPECT_EQ(files.left.name, "b.txt");
    EXPECT_EQ(files.left.path, b);
    EXPECT_EQ(files.right.name, "dir/../a.txt");
    EXPECT_EQ(files.right.path, a);
}

TEST_F(DiffArgumentsFiles, AFileNamedLikeTheOptionIsAFile) {
    // `vermilion --diff -- --diff b.txt`: the option has been left out before (LB-5).
    const std::string named = make_file("--diff");
    const std::string b = make_file("b.txt");
    const DiffFiles files = files_of({arg("--diff", named), arg("b.txt", b)});
    EXPECT_TRUE(files.messages.empty());
    EXPECT_EQ(files.left.name, "--diff");
    EXPECT_EQ(files.left.path, named);
    EXPECT_EQ(files.right.name, "b.txt");
    EXPECT_EQ(files.right.path, b);
}

TEST_F(DiffArgumentsFiles, AnythingButTwoFilesIsTheUsageAlone) {
    const std::string a = make_file("a.txt");
    const std::string gone = path_of("gone.txt");
    for (const std::vector<ArgumentFile>& arguments :
         {std::vector<ArgumentFile>{}, std::vector<ArgumentFile>{arg("a.txt", a)},
          std::vector<ArgumentFile>{arg("gone.txt", gone)},
          std::vector<ArgumentFile>{arg("a.txt", a), arg("a.txt", a), arg("a.txt", a)}}) {
        const DiffFiles files = files_of(arguments);
        EXPECT_EQ(files.messages, (Strings{diff_usage_message()}));
        EXPECT_TRUE(files.left.name.empty());
        EXPECT_TRUE(files.left.path.empty());
        EXPECT_TRUE(files.right.name.empty());
        EXPECT_TRUE(files.right.path.empty());
    }
}

TEST_F(DiffArgumentsFiles, EachRefusalIsGivenInArgumentOrder) {
    const std::string folder = make_dir("folder");
    const DiffFiles files = files_of({arg("gone.txt", path_of("gone.txt")), arg("folder", folder)});
    EXPECT_EQ(files.messages,
              (Strings{"gone.txt does not exist", "folder is a directory, not a file"}));
    EXPECT_TRUE(files.left.path.empty());
    EXPECT_TRUE(files.right.path.empty());
}

TEST_F(DiffArgumentsFiles, OneRefusalIsEnoughToCompareNothing) {
    const std::string a = make_file("a.txt");
    ASSERT_EQ(::mkfifo(path_of("pipe").c_str(), 0600), 0);
    const DiffFiles files = files_of({arg("a.txt", a), arg("pipe", path_of("pipe"))});
    EXPECT_EQ(files.messages, (Strings{"pipe is not a regular file"}));
    EXPECT_TRUE(files.left.name.empty());
    EXPECT_TRUE(files.left.path.empty());
    EXPECT_TRUE(files.right.path.empty());
    const DiffFiles first = files_of({arg("gone.txt", path_of("gone.txt")), arg("a.txt", a)});
    EXPECT_EQ(first.messages, (Strings{"gone.txt does not exist"}));
    EXPECT_TRUE(first.right.name.empty());
    EXPECT_TRUE(first.right.path.empty());
}

TEST_F(DiffArgumentsFiles, TheSameFileTwiceIsAccepted) {
    const std::string a = make_file("a.txt");
    const DiffFiles files = files_of({arg("a.txt", a), arg("./a.txt", a)});
    EXPECT_TRUE(files.messages.empty());
    EXPECT_EQ(files.left.name, "a.txt");
    EXPECT_EQ(files.right.name, "./a.txt");
    EXPECT_EQ(files.left.path, files.right.path);
    const DiffReport report = run(files_request(files, 350000));
    ASSERT_EQ(report.kind, ReportKind::Identical);
    EXPECT_EQ(report.message, "The two texts are identical.");
    EXPECT_EQ(report.formats, "UTF-8, LF on both sides");
}

TEST_F(DiffArgumentsFiles, TheRequestReadsBothFiles) {
    make_file("old.txt");
    make_file("new.txt");
    const DiffRequest request = files_request(accepted("old.txt", "new.txt"), 1234);
    EXPECT_EQ(request.left.kind, SourceKind::File);
    EXPECT_EQ(request.left.path, path_of("old.txt"));
    EXPECT_EQ(request.left.text, "");
    EXPECT_EQ(request.left.name, "'old.txt'");
    EXPECT_EQ(request.left.place, "in 'old.txt'");
    EXPECT_EQ(request.left.syntax_file, path_of("old.txt"));
    EXPECT_EQ(request.right.kind, SourceKind::File);
    EXPECT_EQ(request.right.path, path_of("new.txt"));
    EXPECT_EQ(request.right.text, "");
    EXPECT_EQ(request.right.name, "'new.txt'");
    EXPECT_EQ(request.right.place, "in 'new.txt'");
    EXPECT_EQ(request.right.syntax_file, path_of("new.txt"));
    EXPECT_EQ(request.long_line_limit, 1234u);
    EXPECT_EQ(request.limits.gap_cap, DiffLimits{}.gap_cap);
    EXPECT_EQ(request.limits.step_limit, DiffLimits{}.step_limit);
}

TEST_F(DiffArgumentsFiles, TheWindowNamesBothFiles) {
    put("old.txt", "one\ntwo\nthree\nfour\n");
    put("new.txt", "one\r\nTWO\r\nthree\r\nfour");
    const DiffReport report = run(files_request(accepted("old.txt", "new.txt"), 350000));
    ASSERT_EQ(report.kind, ReportKind::Different);
    EXPECT_EQ(report.message, "Change 1 of 2: line 2 in 'old.txt', line 2 in 'new.txt'");
    EXPECT_EQ(report.formats, "UTF-8, LF in 'old.txt'; UTF-8, CRLF in 'new.txt'");
    EXPECT_EQ(report.newline_note, "No newline at the end of 'new.txt'");
    EXPECT_EQ(report.left_text, "one\ntwo\nthree\nfour");
    EXPECT_EQ(report.right_text, "one\nTWO\nthree\nfour");
}

TEST_F(DiffArgumentsFiles, AFileGoneSinceTheCheckIsMissingInTheWindow) {
    make_file("old.txt");
    make_file("new.txt");
    const DiffFiles files = accepted("old.txt", "new.txt");
    std::error_code ec;
    ASSERT_TRUE(std::filesystem::remove(path_of("new.txt"), ec));
    const DiffReport report = run(files_request(files, 350000));
    ASSERT_EQ(report.kind, ReportKind::Problem);
    EXPECT_EQ(report.message, "Cannot compare: 'new.txt' is missing.");
}

TEST_F(DiffArgumentsFiles, TheLimitOfSettingsAppliesToBothFiles) {
    put("old.txt", "short\n");
    put("new.txt", "0123456789\n");
    const DiffReport report = run(files_request(accepted("old.txt", "new.txt"), 5));
    ASSERT_EQ(report.kind, ReportKind::Problem);
    EXPECT_EQ(report.message, "A line is too long to compare: 'new.txt' has a line of 10 "
                              "characters, and the limit in Settings is 5.");
}

} // namespace
