// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What the editor does with a file that FileOpener found inside an open encrypted project: the
// light editor hands it to Vermilion IDE on the session bus, and the IDE refuses it
// (core/editor_program.h).

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include "core/encrypted_place.h"
#include "core/recovery_store.h"

namespace vermilion::ui {

class EncryptedHandOver {
public:
    struct Callbacks {
        std::function<void(const std::string&)> message; // a line for the status bar
        // An error for a dialog: message and detail.
        std::function<void(const std::string&, const std::string&)> error;
    };

    // `program` is the program the window belongs to.
    EncryptedHandOver(RecoveryProgram program, Callbacks callbacks);

    // Takes the file at `path` (absolute; `title` is its name), which lies inside `place`. First
    // its entry leaves GTK's list of recent files (forget_recent_file in ui/recent_forget.h),
    // since a file dialog may have made one. Then, by encrypted_file_action(): HandOver gives the
    // file's URI to the IDE on the session bus, starting the IDE on PATH with no argument first
    // when it is not running (open_in_ide(), ui/ide_open.h), so the path is never on a command
    // line; once the IDE has taken it the status line says so (handed_over_message); without the
    // IDE, or when it cannot start or does not take the file, an error and a status line say why
    // (hand_over_error). Those come later on the main loop, and never once this object is gone.
    // Refuse: an error and a status line (encrypted_open_refusal). Nothing about the file is
    // written. Main loop only; needs GTK started.
    void take(const std::string& path, const std::string& title, const EncryptedPlace& place) const;

    // For the tests: the PATH that is searched for the IDE, instead of the program's PATH, and
    // how long a started IDE may take to appear on the session bus.
    void set_search_path(std::string search_path) { search_path_ = std::move(search_path); }
    void set_wait_ms(int wait_ms) { wait_ms_ = wait_ms; }

private:
    // The light editor's half of take(): the file handed to the IDE.
    void hand_over(const std::string& path, const std::string& title) const;

    RecoveryProgram program_;
    Callbacks callbacks_;
    std::optional<std::string> search_path_; // set_search_path()
    int wait_ms_;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true); // what a late answer looks at
};

} // namespace vermilion::ui
