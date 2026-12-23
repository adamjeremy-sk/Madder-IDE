// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A timer of the main loop that fires once and is given up when its owner goes.

#pragma once

#include <functional>

typedef struct _GSource GSource;

namespace vermilion {

// One timer on the main context of the thread that starts it: start() replaces the one before,
// cancel() and the destructor give it up, so `due` never runs after its owner has gone. `due`
// runs once, from the main loop; it may start the timer again or destroy it. Not copyable.
class OneShot {
public:
    OneShot() = default;
    ~OneShot();
    OneShot(const OneShot&) = delete;
    OneShot& operator=(const OneShot&) = delete;

    void start(int ms, std::function<void()> due);
    void cancel();
    bool running() const { return source_ != nullptr; }

private:
    GSource* source_ = nullptr;
    std::function<void()> due_;
};

} // namespace vermilion
