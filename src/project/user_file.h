// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// user.vpf: one person's tabs and open folders in a project, read against its list and written
// anew.

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/result.h"
#include "project/xml_reader.h"

namespace vermilion {

// The format version of user.vpf this Vermilion writes (the rule of kProjectFormat).
inline constexpr int kUserFormat = 1;

// user.vpf grows with use: 1 MiB, 32 levels, 50,000 nodes (M3.1's design, 5).
inline constexpr XmlLimits kUserLimits{1024 * 1024, 32, 50000};

// The most tabs and open folders it holds, and the most characters of one path.
inline constexpr std::size_t kUserTabs = 1000;
inline constexpr std::size_t kUserFolders = 10000;
inline constexpr std::size_t kUserPathLength = 4096;

// What user.vpf holds:
//   <user format="1" seal="64 hexadecimal digits: user_seal.h">
//     <tabs>
//       <tab>src/main.cpp</tab>
//       <tab active="yes">src/util.h</tab>
//     </tabs>
//     <folders>
//       <folder>src</folder>
//     </folders>
//   </user>
// Every path is relative to the project's folder, with "/" between its parts.
struct UserFile {
    // The project's secret number (project_token.h), which seals the text and is never in it.
    // parse_user_file() leaves it empty: whoever checks the seal then fills it in (user_store.h).
    std::string token;
    std::vector<std::string> tabs;     // in tab order
    std::optional<std::size_t> active; // the place of the active tab in `tabs`
    std::vector<std::string> folders;  // the folders open in Explorer, in their order
    // Saved by a newer Vermilion: what is known is used; the rest is gone at the next save.
    bool newer = false;
};

// Whether two files hold the same token, tabs, active tab and folders.
bool operator==(const UserFile& a, const UserFile& b);
bool operator!=(const UserFile& a, const UserFile& b);

// Reads `bytes`, the whole text of the user.vpf at `path` (used in messages only), within
// kUserLimits and against its list, all or nothing (check_project_xml). Besides what the reader and
// the list refuse: the attribute "active" holds "yes" and nothing else ("value of attribute active
// on <tab> not yes"), and one tab at most has it ("more than one active <tab>"), each at its tab.
// The seal is not checked here: find_seal() and is_sealed_by() say whose file it is.
Result<UserFile> parse_user_file(std::string_view bytes, const std::string& path);

// The text of `file` in kUserFormat, sealed with its token (seal_text()), which parse_user_file
// always reads back; a token that is not is_project_token(), the empty one included, is an error,
// "not a project's number". A path that cannot be held is left out (not is_user_path()), and so are
// the tabs past kUserTabs, the folders past kUserFolders, and, from the first one that does not
// fit, whatever would make the text larger than kUserLimits allows, tabs before folders. The active
// tab is none when it was left out. A <tabs> or <folders> with nothing in it is not written.
Result<std::string> user_file_text(const UserFile& file);

// Whether user.vpf can hold `path`: relative and inside the project on its text
// (xml_is_relative_path), printable (xml_is_printable_text), and at most kUserPathLength
// characters. A file whose name is not such text is not remembered.
bool is_user_path(std::string_view path);

} // namespace vermilion
