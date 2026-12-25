// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The launch `vermilion --diff FILE1 FILE2`: its two files and their refusals, the names of their
// sides and the request of the comparison.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/diff_job.h"
#include "core/open_arguments.h"

namespace vermilion {

// The option that shows two files in the diff window instead of opening them in the editor (M2.6,
// design item 7, amendment A2). It may stand anywhere among the options, before the "--" that ends
// them (core/launch_arguments.h).
inline constexpr std::string_view kDiffOption = "--diff";

// "--diff needs exactly two files: vermilion --diff FILE1 FILE2"
std::string diff_usage_message();

// One file of the comparison.
struct DiffFile {
    std::string name; // as typed: the pane label, and quoted in the window's sentences
    std::string path; // the absolute native path
};

// The two files of a launch, or why they cannot be compared.
struct DiffFiles {
    // The refusals, one line each for the launching terminal, in argument order; empty when the
    // two files can be compared.
    std::vector<std::string> messages;
    DiffFile left;  // the first file; empty while `messages` is not
    DiffFile right; // the second file; empty while `messages` is not
};

// Checks the file names of a launch with kDiffOption (split_launch_arguments() has left the option
// out, core/launch_arguments.h), each already resolved by the caller against the launch's working
// folder; a file named like the option is a file here. Not exactly two: diff_usage_message()
// alone. `looks` holds what look_at_path() found at each of them, in order (the caller asks on
// worker threads, LB-31); one without an answer counts as Missing. Then each of the two, the first
// before the second: no path gives not_local_message(name); a path inside an open encrypted project
// gives encrypted_file_message(name, digits) (core/encrypted_messages.h), whatever it is; otherwise
// its kind gives Missing: missing_no_terminal_message(name), Directory: directory_message(name),
// Other: not_regular_message(name), File: accepted. When both are accepted, `left` and `right` hold
// them (the same path twice is accepted). Nothing is asked and nothing is created.
DiffFiles make_diff_files(const std::vector<ArgumentFile>& files,
                          const std::vector<std::optional<PathLook>>& looks);

// The name of a file's side in the middle of a sentence: NAME in single quotes, "'a.txt'".
std::string quoted_file_name(std::string_view name);

// The place of a file's side after line numbers: "in 'a.txt'".
std::string file_place(std::string_view name);

// The comparison of the two files of `files`: both sides of kind File, with their paths, with
// quoted_file_name() and file_place() of their names, and with their paths as their syntax_file.
// `long_line_limit` is the limit of Settings; the limits stay at their defaults.
DiffRequest files_request(const DiffFiles& files, std::uint64_t long_line_limit);

} // namespace vermilion
