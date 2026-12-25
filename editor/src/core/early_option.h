// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The options a program answers before GTK starts (--help, -h, --version, --make-default,
// --revert-default): they need no display and never reach a running editor.

#pragma once

#include <string_view>

namespace vermilion {

inline constexpr std::string_view kHelpOption = "--help";
inline constexpr std::string_view kShortHelpOption = "-h";
inline constexpr std::string_view kVersionOption = "--version";
inline constexpr std::string_view kMakeDefaultOption = "--make-default";
inline constexpr std::string_view kRevertDefaultOption = "--revert-default";
// The argument that ends the options: every argument after it is a file name (LB-5).
inline constexpr std::string_view kEndOfOptions = "--";

// What a launch asks before anything else.
enum class EarlyOption {
    // Nothing: the arguments go to the application (files, --diff).
    None,
    // kHelpOption or kShortHelpOption: print the program's usage and exit.
    Help,
    // kVersionOption: print the version line and exit.
    Version,
    // kMakeDefaultOption: make the editor the user's default program for its types, and exit.
    MakeDefault,
    // kRevertDefaultOption: put the user's earlier default programs back, and exit.
    RevertDefault,
};

// The early option among main()'s arguments argv[1] to argv[argc - 1]; argv[0], the program's
// own name, never counts. Only the arguments before the first kEndOfOptions are read. Of those,
// the first that is kHelpOption, kShortHelpOption or kVersionOption wins, wherever it stands
// (before, between or after files and --diff). kMakeDefaultOption and kRevertDefaultOption count
// only as the only argument (argc is 2): anywhere else they are not options, so a file of that
// name among the names a wildcard gives never changes the default programs (LB-5). An argument
// counts only when it is exactly the option: "--helper", "--version=1", "-H" and "./--help" are
// not options. Null entries are skipped; a null argv, or argc below 2, is None.
EarlyOption early_option(int argc, const char* const* argv);

} // namespace vermilion
