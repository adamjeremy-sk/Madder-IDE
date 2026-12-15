// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The format version every project file names, and the check of a whole file against its list by
// that version.

#pragma once

#include <string>

#include "core/result.h"
#include "project/xml_allowlist.h"
#include "project/xml_tree.h"

namespace vermilion {

// The attribute of the root element that names the file's format version (a name never changes).
inline constexpr const char* kFormatAttribute = "format";

// The format a checked file has.
struct ProjectFormat {
    int version = 0;
    // The file is of a newer version than this Vermilion knows: what is not on the list was passed
    // over, and the file is never written, since only part of it is understood.
    bool newer = false;
};

// Checks the whole of `document` against `root`, the rule of its root element (which lists
// kFormatAttribute as required), by the version the file names. In a file of version `known` or
// older, anything not on the list refuses the file (XmlUnknown::Refuse); in a newer one it is
// passed over (XmlUnknown::Skip), and what is on the list is checked all the same. A version is a
// whole number from 1 to 9999 with no leading zero; any other value is refused at the root,
// "value of attribute format on <x> not a format version". Every other failure is check_xml's.
Result<ProjectFormat> check_project_xml(const XmlDocument& document, const XmlElementRule& root,
                                        int known, const std::string& path);

} // namespace vermilion
