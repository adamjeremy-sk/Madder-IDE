// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The looks at a launch's arguments, made one after the other, for the tests of what is done with
// them (the program makes them on worker threads: ui/argument_looks.h).

#pragma once

#include <optional>
#include <vector>

#include "core/open_arguments.h"

inline std::vector<std::optional<vermilion::PathLook>>
look_at_all(const std::vector<vermilion::ArgumentFile>& arguments,
            const vermilion::KernelView& kernel = {}) {
    std::vector<std::optional<vermilion::PathLook>> looks;
    for (const vermilion::ArgumentFile& argument : arguments) {
        looks.push_back(argument.path
                            ? std::optional(vermilion::look_at_path_in(*argument.path, kernel))
                            : std::nullopt);
    }
    return looks;
}
