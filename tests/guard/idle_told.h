// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// What an idle source has told a guard test: its answer to start() and its stop, written down by
// the events the test gives it.

#pragma once

#include <string>

#include "apps/vermilion-guard/idle_source.h"

namespace guard_test {

struct Told {
    bool answered = false;
    bool started = false;
    std::string refusal; // the refusal's words, when it did not start
    std::string stopped; // the stop's reason; empty while none came
};

// Events that write into `told`, which must outlive the source.
inline vermilion::IdleSourceEvents events_into(Told& told) {
    vermilion::IdleSourceEvents events;
    events.started = [&told](const vermilion::Status& status) {
        told.answered = true;
        told.started = status.is_ok();
        told.refusal = status.is_ok() ? std::string() : status.error().message;
    };
    events.stopped = [&told](const std::string& reason) { told.stopped = reason; };
    return events;
}

} // namespace guard_test
