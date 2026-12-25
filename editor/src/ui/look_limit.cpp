// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// LookLimit: each look gets a timer; the first of the look's answer and the timer's wins.

#include "ui/look_limit.h"

#include <utility>

namespace vermilion::ui {

LookLimit::LookLimit(Look look, unsigned limit_ms)
    : look_(std::move(look)), limit_ms_(limit_ms), self_(std::make_shared<LookLimit*>(this)) {}

LookLimit::~LookLimit() {
    *self_ = nullptr;
}

void LookLimit::start(DocumentId id, std::function<void(FileLook)> done) {
    if (!look_) {
        done(FileLook::Unknown);
        return;
    }
    const unsigned number = ++next_;
    Waiting& waiting = waiting_[number];
    waiting.done = std::move(done);
    waiting.timer = std::make_unique<GlibTimer>();
    waiting.timer->start(limit_ms_, [this, number] { answer(number, FileLook::Unknown); });
    std::shared_ptr<LookLimit*> self = self_;
    look_(id, [self, number](FileLook look) {
        if (*self != nullptr) {
            (*self)->answer(number, look);
        }
    });
}

// Erasing the entry also removes its timer, even from inside the timer's own call (GlibTimer
// allows that); done runs last because it may destroy this object.
void LookLimit::answer(unsigned number, FileLook look) {
    auto found = waiting_.find(number);
    if (found == waiting_.end()) {
        return;
    }
    std::function<void(FileLook)> done = std::move(found->second.done);
    waiting_.erase(found);
    done(look);
}

} // namespace vermilion::ui
