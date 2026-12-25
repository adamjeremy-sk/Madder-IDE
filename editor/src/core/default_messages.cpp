// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Implementation of the lines --make-default and --revert-default print.

#include "core/default_messages.h"
#include "core/translate.h"

namespace vermilion {
namespace {

// The last line of a report whose run changed the user's defaults: a running file manager may still
// hold the defaults it read when it started.
std::string restart_line() {
    return std::string(
               tr("A file manager that is already open may need a restart to see the change.")) +
           "\n";
}

std::string counted(const char* text, int count) {
    return fill(text, {{"count", std::to_string(count)}}) + "\n";
}

} // namespace

std::string make_default_report(int before, int defaults, int total) {
    std::string text =
        fill(tr("Vermilion is the default for {count} of {total} types."),
             {{"count", std::to_string(defaults)}, {"total", std::to_string(total)}}) +
        "\n";
    const int left = total - defaults;
    if (left > 0) {
        text += counted(
            tr_count("{count} stays with another program (a desktop-specific setting wins).",
                     "{count} stay with other programs (a desktop-specific setting wins).",
                     static_cast<std::uint64_t>(left)),
            left);
    }
    if (defaults > before) {
        text += restart_line();
    }
    return text;
}

std::string revert_default_report(int put_back, int removed) {
    std::string text;
    if (put_back > 0) {
        text += counted(tr_count("Your earlier program is back for {count} type.",
                                 "Your earlier programs are back for {count} types.",
                                 static_cast<std::uint64_t>(put_back)),
                        put_back);
    }
    if (removed > 0) {
        text += counted(tr_count("{count} type uses the system's default again.",
                                 "{count} types use the system's default again.",
                                 static_cast<std::uint64_t>(removed)),
                        removed);
    }
    if (text.empty()) {
        return std::string(
                   tr("Vermilion was not your default for any of its types: nothing changed.")) +
               "\n";
    }
    return text + restart_line();
}

std::string not_installed_message(const std::string& desktop_id) {
    return fill(tr("Vermilion is not installed: there is no {file} in the applications folders."),
                {{"file", desktop_id}}) +
           "\n";
}

} // namespace vermilion
