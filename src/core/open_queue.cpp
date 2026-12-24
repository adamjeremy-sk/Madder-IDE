// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// OpenQueue: which path is looked at next, which file opens next, and which ones are late.

#include "core/open_queue.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/open_arguments.h"

namespace vermilion {

void OpenQueue::push(OpenBatch batch) {
    const auto shared = std::make_shared<const OpenBatch>(std::move(batch));
    for (const std::string& path : shared->paths) {
        Entry entry;
        entry.ticket = next_ticket_++;
        entry.turn.batch = shared;
        entry.turn.path = path;
        entries_.push_back(std::move(entry));
    }
}

std::optional<OpenQueue::Look> OpenQueue::next_look(std::int64_t now_us) {
    std::size_t looking = 0;
    for (Entry& entry : entries_) {
        if (entry.state == State::Looking && ++looking >= kLooksAtOnce) {
            return std::nullopt;
        }
        if (entry.state == State::Waiting) {
            entry.state = State::Looking;
            entry.began_us = now_us;
            return Look{entry.ticket, entry.turn.path};
        }
    }
    return std::nullopt;
}

void OpenQueue::looked(std::uint64_t ticket, std::optional<PathLook> look) {
    for (Entry& entry : entries_) {
        if (entry.ticket == ticket && entry.state == State::Looking) {
            entry.state = State::Answered;
            entry.turn.look = std::move(look);
            return;
        }
    }
}

std::optional<OpenTurn> OpenQueue::next() {
    if (busy()) {
        return std::nullopt;
    }
    for (auto at = entries_.begin(); at != entries_.end(); ++at) {
        if (at->state == State::Answered) {
            current_ = std::make_unique<OpenTurn>(std::move(at->turn));
            entries_.erase(at);
            return *current_;
        }
        if (!at->turn.late) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

void OpenQueue::finished() {
    current_.reset();
}

bool OpenQueue::held_back() const {
    bool held = false;
    for (const Entry& entry : entries_) {
        if (entry.state == State::Answered) {
            return held;
        }
        held = held || !entry.turn.late;
    }
    return false;
}

void OpenQueue::go_past() {
    std::size_t end = 0; // one past the last answered file
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].state == State::Answered) {
            end = i + 1;
        }
    }
    for (std::size_t i = 0; i < end; ++i) {
        if (entries_[i].state != State::Answered) {
            entries_[i].turn.late = true;
        }
    }
}

std::vector<std::string> OpenQueue::overdue(std::int64_t now_us, std::int64_t limit_us) {
    std::vector<std::string> paths;
    bool found = false;
    for (Entry& entry : entries_) {
        const bool too_long = entry.state == State::Looking && now_us - entry.began_us >= limit_us;
        found = found || too_long;
        // A file whose look has not begun waits for the threads of the ones that hang.
        const bool behind = found && entry.state == State::Waiting;
        if ((too_long || behind) && !entry.told) {
            entry.told = true;
            entry.turn.late = true;
            paths.push_back(entry.turn.path);
        }
    }
    return paths;
}

std::optional<std::int64_t> OpenQueue::oldest_look_us() const {
    std::optional<std::int64_t> oldest;
    for (const Entry& entry : entries_) {
        if (entry.state == State::Looking && !entry.told) {
            oldest = oldest ? std::min(*oldest, entry.began_us) : entry.began_us;
        }
    }
    return oldest;
}

bool OpenQueue::idle() const {
    return !busy() && std::all_of(entries_.begin(), entries_.end(), [](const Entry& entry) {
        return entry.turn.late && entry.state != State::Answered;
    });
}

std::vector<OpenQueue::Kept> OpenQueue::kept_waiting() const {
    std::vector<Kept> kept;
    if (current_ != nullptr && current_->batch->kept) {
        kept.push_back(Kept{current_->batch, current_->path});
    }
    for (const Entry& entry : entries_) {
        if (entry.turn.batch->kept) {
            kept.push_back(Kept{entry.turn.batch, entry.turn.path});
        }
    }
    return kept;
}

} // namespace vermilion
