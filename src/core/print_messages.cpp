// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The messages about printing.

#include "core/print_messages.h"

#include <cstddef>
#include <string>

#include "core/translate.h"

namespace vermilion {

std::string printed_message(const std::string& title, std::size_t pages) {
    return fill(
        tr_count("Printed “{title}”: {count} page.", "Printed “{title}”: {count} pages.", pages),
        {{"title", title}, {"count", std::to_string(pages)}});
}

std::string printed_to_file_message(const std::string& title, const std::string& path,
                                    std::size_t pages) {
    return fill(tr_count("Printed “{title}” to {path}: {count} page.",
                         "Printed “{title}” to {path}: {count} pages.", pages),
                {{"title", title}, {"path", path}, {"count", std::to_string(pages)}});
}

std::string print_failed_message(const std::string& title) {
    return fill(tr("Could not print “{title}”"), {{"title", title}});
}

std::string still_printing_message(const std::string& title) {
    return fill(tr("“{title}” is still being printed."), {{"title", title}});
}

std::string closing_after_print_message(const std::string& title) {
    return fill(tr("Printing “{title}”, then closing. Close again to stop now."),
                {{"title", title}});
}

} // namespace vermilion
