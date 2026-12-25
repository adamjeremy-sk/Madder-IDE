// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lines --make-default and --revert-default print.

#pragma once

#include <string>

namespace vermilion {

// What --make-default prints when it is done: "Vermilion is the default for N of T types." Then,
// when some types are left with other programs, how many and why: "M stay with other programs (a
// desktop-specific setting wins)." ("1 stays with another program (...)." for one). Then, when
// `defaults` is more than `before` (the types whose default was the editor before the run): "A file
// manager that is already open may need a restart to see the change." Each line ends with a line
// feed.
std::string make_default_report(int before, int defaults, int total);

// What --revert-default prints when it is done: "Your earlier programs are back for N types." when
// it put any back ("Your earlier program is back for 1 type." for one), then "M types use the
// system's default again." when it took the editor out of any ("1 type uses ..." for one). When it
// did neither: "Vermilion was not your default for any of its types: nothing changed." When it
// did either, last: "A file manager that is already open may need a restart to see the change."
// Each line ends with a line feed.
std::string revert_default_report(int put_back, int removed);

// What --make-default prints when the editor's own desktop entry cannot be found, so that nothing
// can be made its default: "Vermilion is not installed: there is no <desktop_id> in the
// applications folders." and a line feed.
std::string not_installed_message(const std::string& desktop_id);

} // namespace vermilion
