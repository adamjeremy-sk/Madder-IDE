// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of early_option(): sorts main()'s arguments before GTK starts.

#include "core/early_option.h"

namespace vermilion {

EarlyOption early_option(int argc, const char* const* argv) {
    if (argv == nullptr) {
        return EarlyOption::None;
    }
    if (argc == 2 && argv[1] != nullptr) {
        const std::string_view arg = argv[1];
        if (arg == kMakeDefaultOption) {
            return EarlyOption::MakeDefault;
        }
        if (arg == kRevertDefaultOption) {
            return EarlyOption::RevertDefault;
        }
    }
    for (int i = 1; i < argc; i++) {
        if (argv[i] == nullptr) {
            continue;
        }
        const std::string_view arg = argv[i];
        if (arg == kEndOfOptions) {
            break;
        }
        if (arg == kHelpOption || arg == kShortHelpOption) {
            return EarlyOption::Help;
        }
        if (arg == kVersionOption) {
            return EarlyOption::Version;
        }
    }
    return EarlyOption::None;
}

} // namespace vermilion
