// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The files waiting to be opened: their paths are looked at together, and they open one at a time.

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/open_arguments.h"

namespace vermilion {

// Files asked for together, in the order of their tabs.
struct OpenBatch {
    std::vector<std::string> paths; // absolute
    // Whether a file goes on the list of recent files when it opens (core/recent_files.h; the tabs
    // reopened at a start do not).
    bool remember = true;
    // The tabs of the last quit: one that has not come back when the program quits stays on the
    // list for the next start (LB-31).
    bool kept = false;
    // Told of a path that is missing, a folder or not a regular file, instead of the usual status
    // line and error. May be empty.
    std::function<void(const std::string& path, PathKind kind)> refused = {};
};

// A file whose turn it is.
struct OpenTurn {
    std::shared_ptr<const OpenBatch> batch;
    std::string path;
    std::optional<PathLook> look; // nothing when the caller knew that the file is open already
    // Others went ahead of it, or it took too long: it opens in its place among the tabs, without
    // coming to the front.
    bool late = false;
};

// A state machine with no I/O and no clock. The caller starts a look for each path that next_look()
// gives and hands the answers in as they come; next() then gives the files in the order they were
// asked for, one at a time. A path whose look does not answer (a network share that is down, a
// disk that spins up) holds the files behind it back only until go_past() or overdue() calls it
// late (LB-31).
class OpenQueue {
public:
    // The most looks on their way at once: each needs a thread, for as long as its share is silent.
    static constexpr std::size_t kLooksAtOnce = 64;

    struct Look {
        std::uint64_t ticket = 0;
        std::string path;
    };

    // Appends the files of `batch`. Nothing starts.
    void push(OpenBatch batch);

    // The next path to look at, whose look begins at `now_us`; nothing when every path is being
    // looked at or answered, or kLooksAtOnce are on their way.
    std::optional<Look> next_look(std::int64_t now_us);

    // The answer to a look; nothing for `look` when the file is open already, so that no look is
    // needed. An unknown ticket is ignored.
    void looked(std::uint64_t ticket, std::optional<PathLook> look);

    // The next file, which marks the queue busy: the first one that is answered, with every file
    // before it answered or late. Nothing while the queue is busy.
    std::optional<OpenTurn> next();

    // The file that next() returned is done (opened, refused, cancelled or failed).
    void finished();

    // True while an answered file waits only for the answers of files before it.
    bool held_back() const;

    // Calls every file late that holds an answered one back.
    void go_past();

    // Calls every file late whose look began `limit_us` or longer before `now_us`, with those that
    // wait for a look behind it. Returns the paths that it has not returned before.
    std::vector<std::string> overdue(std::int64_t now_us, std::int64_t limit_us);

    // When the oldest look began of the files that overdue() has not returned; nothing without one.
    std::optional<std::int64_t> oldest_look_us() const;

    bool busy() const { return current_ != nullptr; }

    // True when nothing is left to do now: not busy, and only late files wait.
    bool idle() const;

    // True when no file waits and none is running.
    bool empty() const { return !busy() && entries_.empty(); }

    // The files of batches that are `kept` and have not come back yet, the running one included,
    // each with its batch, in order.
    struct Kept {
        std::shared_ptr<const OpenBatch> batch;
        std::string path;
    };
    std::vector<Kept> kept_waiting() const;

private:
    enum class State { Waiting, Looking, Answered };

    struct Entry {
        std::uint64_t ticket = 0;
        OpenTurn turn;
        State state = State::Waiting;
        std::int64_t began_us = 0; // Looking: when the look began
        bool told = false;         // overdue() has returned it
    };

    std::deque<Entry> entries_; // in the order they were asked for
    std::unique_ptr<OpenTurn> current_;
    std::uint64_t next_ticket_ = 1;
};

} // namespace vermilion
