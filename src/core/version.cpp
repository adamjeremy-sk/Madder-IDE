// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of the version string, from the header CMake writes (version_build.h).

#include "core/version.h"

#include "version_build.h"

namespace vermilion {

const char* version() {
    return kBuildVersion;
}

std::string version_line(std::string_view name) {
    return std::string(name) + " " + kBuildVersion;
}

} // namespace vermilion
