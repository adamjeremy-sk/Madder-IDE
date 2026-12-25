// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of the version string, from the header CMake writes (version_build.h).

#include "core/version.h"

#include "core/editor_program.h"
#include "version_build.h"

namespace vermilion {

const char* version() {
    return kBuildVersion;
}

std::string program_version() {
    return program().version.empty() ? kBuildVersion : program().version;
}

std::string version_line(std::string_view name) {
    return std::string(name) + " " + program_version();
}

} // namespace vermilion
