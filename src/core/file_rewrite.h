// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A file's whole text written again, keeping its mode and, when it is a symbolic link, the link.

#pragma once

#include <string>

#include "core/result.h"

namespace vermilion {

// The most symbolic links rewrite_file() follows from `path` to the file it writes.
inline constexpr int kMaxLinksFollowed = 40;

// The file that `path` leads to: `path` itself unless it is a symbolic link, else the end of its
// chain of links, whether that file exists or not (a relative link is read from the folder that
// holds it). The folder of a file found through a link is given without links and "..": what
// follows a linked folder's ".." is not where the text of the path says, and GFile goes by the
// text. An error when the links go round or pass kMaxLinksFollowed, when one cannot be read, or
// when the last one leads into a folder that is not there.
Result<std::string> link_target(const std::string& path);

// Writes `contents` (any bytes, NUL included) as the whole text of the file at `path`, the way
// g_file_set_contents() does (a temporary file beside it, renamed over it), with two differences
// (LB-8):
// - When `path` is a symbolic link, the file it leads to (link_target) is written and the link
//   stays. A link whose file is missing makes that file.
// - A file that exists keeps its permission bits exactly (0600 stays 0600, and 0664 stays 0664
//   whatever the umask). A new file gets 0666 less the umask, as GIO gives it.
// An error (the message names the cause) when the links go round or pass kMaxLinksFollowed, when
// the file is anything but a regular file (a folder, a FIFO: nothing is written to it), or when
// the write or the mode fails; a failed write leaves the old file as it was.
Status rewrite_file(const std::string& path, const std::string& contents);

} // namespace vermilion
