// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Hands a file to Vermilion IDE on the session bus, starting the IDE first when it is not running,
// so that the file's path never goes on a command line, which every account can read
// (/proc/PID/cmdline; review 2, finding 2).

#pragma once

#include <functional>
#include <string>

namespace vermilion::ui {

// How long a started IDE may take to own its name on the session bus, and to answer.
inline constexpr int kIdeWaitMs = 10000;

// Where open_in_ide() looks for the IDE (the value of PATH), and how long it waits for it.
struct IdeOpenRules {
    std::string search_path;
    int wait_ms = kIdeWaitMs;
};

// Asks Vermilion IDE to open the file `path` (absolute) through org.gtk.Application.Open, as
// GLib's GApplication exports it at the IDE's object path: the file's URI, no hint, no platform
// data. When no process owns the IDE's name (kIdeApplicationId, core/editor_program.h) on the
// session bus, it first starts the IDE found on rules.search_path (find_ide()) with no argument
// at all, without a shell and with standard input from /dev/null, and waits for the name, at most
// rules.wait_ms, on the main loop, never blocking it; then it calls Open. `done` is called once,
// on the main loop, perhaps before open_in_ide() returns: with an empty text when the IDE took the
// file, else with the WHY of hand_over_error() (core/encrypted_messages.h): kNoIdeReason,
// ide_not_started_reason() (kIdeSilentReason when the name did not appear in time), or
// ide_refused_reason() (no session bus, or Open failed). Main loop only.
void open_in_ide(const std::string& path, const IdeOpenRules& rules,
                 std::function<void(const std::string& why)> done);

} // namespace vermilion::ui
