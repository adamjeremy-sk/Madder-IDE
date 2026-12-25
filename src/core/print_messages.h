// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the status bar and the error dialog say of a print.

#pragma once

#include <cstddef>
#include <string>

namespace vermilion {

// "Printed “T”: 3 pages." and "Printed “T” to F: 1 page."
std::string printed_message(const std::string& title, std::size_t pages);
std::string printed_to_file_message(const std::string& title, const std::string& path,
                                    std::size_t pages);

// "Could not print “T”"; the reason is the dialog's detail.
std::string print_failed_message(const std::string& title);

// "“T” is still being printed.": why nothing else is printed just now; and what a window
// says that was to close: "Printing “T”, then closing. Close again to stop now."
std::string still_printing_message(const std::string& title);
std::string closing_after_print_message(const std::string& title);

} // namespace vermilion
