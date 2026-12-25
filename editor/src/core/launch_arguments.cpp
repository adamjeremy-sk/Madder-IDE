// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of split_launch_arguments(): the --diff option and the file names of a launch.

#include "core/launch_arguments.h"

#include <string_view>

#include "core/diff_arguments.h"
#include "core/early_option.h"

namespace vermilion {

LaunchArguments split_launch_arguments(int argc, const char* const* argv) {
    LaunchArguments result;
    if (argv == nullptr) {
        return result;
    }
    bool options = true;
    for (int i = 1; i < argc; i++) {
        if (argv[i] == nullptr) {
            continue;
        }
        const std::string_view arg = argv[i];
        if (options) {
            if (arg == kEndOfOptions) {
                options = false;
                continue;
            }
            if (arg == kDiffOption) {
                result.diff = true;
                continue;
            }
        }
        result.files.emplace_back(arg);
    }
    return result;
}

} // namespace vermilion
