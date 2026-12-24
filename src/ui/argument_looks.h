// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Looks at the paths of a launch's arguments on worker threads (LB-31).

#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/open_arguments.h"
#include "ui/background_task.h"
#include "ui/glib_timer.h"

namespace vermilion::ui {

// Looks at every argument that has a path, at most OpenQueue::kLooksAtOnce at a time, each on a
// thread of its own, so that a network share that does not answer holds up nothing else. Main loop
// only.
class ArgumentLooks {
public:
    // The answers, one place for each argument in order: nothing for one without a path, or whose
    // share is still silent.
    using Looks = std::vector<std::optional<PathLook>>;
    using Looker = std::function<PathLook(const std::string&)>;

    struct Callbacks {
        // Every path has answered. Runs once, from the main loop, never inside start().
        std::function<void()> done;
        // No answer has come for `silent_ms`, and one is still missing. Runs once at most, before
        // done(). May destroy this object, as done() may.
        std::function<void()> silent;
    };

    ArgumentLooks(std::vector<ArgumentFile> arguments, unsigned silent_ms, Callbacks callbacks,
                  Looker looker = look_at_path);

    ArgumentLooks(const ArgumentLooks&) = delete;
    ArgumentLooks& operator=(const ArgumentLooks&) = delete;

    void start();

    const std::vector<ArgumentFile>& arguments() const { return arguments_; }
    const Looks& looks() const { return looks_; }

    // The paths that have not answered yet, in order.
    std::vector<std::string> waiting() const;

private:
    void start_looks();
    void on_answer(std::size_t place, PathLook look);
    void wait_for_silence();

    std::vector<ArgumentFile> arguments_;
    unsigned silent_ms_;
    Callbacks callbacks_;
    Looker looker_;
    Looks looks_;
    std::size_t next_ = 0;    // the next argument to look at
    std::size_t running_ = 0; // looks on their way
    bool silence_told_ = false;
    GlibTimer silence_;     // silent(), or done() for no path at all
    BackgroundScope scope_; // last, so that no answer comes while the rest goes
};

} // namespace vermilion::ui
