// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The arguments of a launch that reach the application: the --diff option and the file names,
// split at the "--" that ends the options (LB-5).

#pragma once

#include <string>
#include <vector>

namespace vermilion {

// A launch's arguments, sorted.
struct LaunchArguments {
    bool diff = false;              // kDiffOption stood among the options
    std::vector<std::string> files; // the file names, in argument order, exactly as given
};

// Sorts a launch's arguments argv[1] to argv[argc - 1]; argv[0], the program's own name, never
// counts. Before the first kEndOfOptions (core/early_option.h), an argument that is exactly
// kDiffOption (core/diff_arguments.h) is the option, as often as it stands there; every other
// argument is a file name, whatever it starts with. That first kEndOfOptions is dropped, and every
// argument after it is a file name, kDiffOption and kEndOfOptions included. Null entries are
// skipped; a null argv, or argc below 2, gives no option and no file.
LaunchArguments split_launch_arguments(int argc, const char* const* argv);

} // namespace vermilion
