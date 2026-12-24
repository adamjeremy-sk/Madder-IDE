// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// ArgumentLooks: starts the looks, a few at a time, and watches for silence between the answers.

#include "ui/argument_looks.h"

#include <cstddef>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "core/open_arguments.h"
#include "core/open_queue.h"

namespace vermilion::ui {

ArgumentLooks::ArgumentLooks(std::vector<ArgumentFile> arguments, unsigned silent_ms,
                             Callbacks callbacks, Looker looker)
    : arguments_(std::move(arguments)), silent_ms_(silent_ms), callbacks_(std::move(callbacks)),
      looker_(std::move(looker)), looks_(arguments_.size()) {}

void ArgumentLooks::start() {
    start_looks();
    if (running_ == 0) {
        silence_.start(0, [done = callbacks_.done] { done(); });
        return;
    }
    wait_for_silence();
}

std::vector<std::string> ArgumentLooks::waiting() const {
    std::vector<std::string> paths;
    for (std::size_t i = 0; i < arguments_.size(); ++i) {
        if (arguments_[i].path && !looks_[i]) {
            paths.push_back(*arguments_[i].path);
        }
    }
    return paths;
}

void ArgumentLooks::start_looks() {
    for (; next_ < arguments_.size() && running_ < OpenQueue::kLooksAtOnce; ++next_) {
        if (!arguments_[next_].path) {
            continue;
        }
        ++running_;
        scope_.run<PathLook>(
            [path = *arguments_[next_].path, looker = looker_](const CancelCheck&) {
                return looker(path);
            },
            [this, place = next_](PathLook look) { on_answer(place, std::move(look)); },
            BackgroundPriority::Own);
    }
}

void ArgumentLooks::on_answer(std::size_t place, PathLook look) {
    looks_[place] = std::move(look);
    --running_;
    start_looks();
    if (running_ == 0) {
        silence_.stop();
        const std::function<void()> done = callbacks_.done; // it may destroy this object
        done();
        return;
    }
    wait_for_silence();
}

// Counted from the last answer, so that a launch with thousands of names is not taken for silent.
void ArgumentLooks::wait_for_silence() {
    if (silence_told_) {
        return;
    }
    silence_.start(silent_ms_, [this] {
        silence_told_ = true;
        const std::function<void()> silent = callbacks_.silent; // it may destroy this object
        silent();
    });
}

} // namespace vermilion::ui
