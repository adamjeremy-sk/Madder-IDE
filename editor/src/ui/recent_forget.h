// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// GTK's own list of recent files (recently-used.xbel), to which GTK's file dialogs add the file
// chosen: the entries of files that must not be there are taken out.

#pragma once

#include <string>

namespace vermilion::ui {

// Takes the entry of the local file `path` out of GTK's list of recent files (the default
// GtkRecentManager), now and again whenever the list changes later in this run of the program:
// a file dialog adds its entry a moment after it has returned the file (GTK asks the file's type
// first), and another program may add it at any time. A file that has no entry is left as it is;
// nothing else about the file is written. The files to keep out are held in memory only, for the
// rest of the run. Main loop only; needs GTK started (a display).
void forget_recent_file(const std::string& path);

} // namespace vermilion::ui
