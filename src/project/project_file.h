// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// project.vpf: what a project's shared file holds, read against its list and written anew.

#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "core/result.h"
#include "project/xml_reader.h"

namespace vermilion {

// The format version of project.vpf this Vermilion writes. Every release that adds anything to the
// file raises it, and an element never changes its meaning (docs/coding-guidelines.md).
inline constexpr int kProjectFormat = 1;

// project.vpf does not grow with use: 256 KiB, 16 levels, 10,000 nodes (M3.1's design, 5).
inline constexpr XmlLimits kProjectLimits{256 * 1024, 16, 10000};

// The most characters of a project's name.
inline constexpr std::size_t kProjectNameLength = 100;

// What project.vpf holds (the spelling language is optional, LB-34):
//   <project format="1">
//     <name>WeatherAPP</name>
//     <spelling-language>en_GB</spelling-language>
//   </project>
struct ProjectFile {
    std::string name;
    // The language the project's text is spell checked in (is_language_tag); empty when the file
    // names none, and the person's own choice applies.
    std::string spelling_language;
    int format = kProjectFormat;
    // Saved by a newer Vermilion: the name is used, and the file is never written.
    bool newer = false;
};

// Reads `bytes`, the whole text of the project.vpf at `path` (used in messages only), within
// kProjectLimits and against its list, all or nothing (check_project_xml). Besides what the reader
// and the list refuse, a name that is not is_project_name() is refused at its element: "value of
// <name> empty" when it holds nothing but spaces, else "value of <name> begins or ends with a
// space"; and a spelling language that is not is_language_tag() at its own: "value of
// <spelling-language> not a language tag". Every error reads "Could not read PATH: line L, column
// C: REASON", or without the place.
Result<ProjectFile> parse_project_file(std::string_view bytes, const std::string& path);

// The text of a new project.vpf for a project named `name`, in kProjectFormat, with a
// <spelling-language> when `spelling_language` is not empty; `name` must be is_project_name(), else
// the error "not a project name", and a spelling language is_language_tag(), else "not a language
// tag".
Result<std::string> project_file_text(const std::string& name,
                                      const std::string& spelling_language = std::string());

// Whether `name` can name a project: one line of printable characters (xml_is_printable_text), 1 to
// kProjectNameLength of them, with no space at either end.
bool is_project_name(std::string_view name);

// The name a project in the folder `folder` (a native path) starts with: the folder's own name
// with every character that a project's name cannot hold left out, no space at either end, and at
// most kProjectNameLength characters; "Project" when nothing is left.
std::string project_name_for(const std::string& folder);

} // namespace vermilion
