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
    std::uint64_t ticket = 0; // of its looks, the same for as long as it is in the queue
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
    // The most looks on their way at once, without those that overdue() has returned: each needs a
    // thread, for as long as its share is silent.
    static constexpr std::size_t kLooksAtOnce = 64;
    // The most with those, so that a list of thousands on a dead share does not take a thread each.
    static constexpr std::size_t kMostLooks = 512;

    struct Look {
        std::uint64_t ticket = 0;
        std::string path;
        bool again = false; // look_again() asked for it: it is needed also when the file is open
    };

    // Appends the files of `batch`. Nothing starts.
    void push(OpenBatch batch);

    // The next path to look at, whose look begins at `now_us`; nothing when every path is being
    // looked at or answered, or as many as may go at once are on their way. A path that is being
    // looked at already is not given again: the one answer is for both.
    std::optional<Look> next_look(std::int64_t now_us);

    // The answer to a look; nothing for `look` when the file is open already, so that no look is
    // needed. An unknown ticket is ignored.
    void looked(std::uint64_t ticket, std::optional<PathLook> look);

    // The next file, which marks the queue busy: the first one that is answered, with every file
    // before it answered or late. Nothing while the queue is busy.
    std::optional<OpenTurn> next();

    // The file that next() returned is done (opened, refused, cancelled or failed).
    void finished();

    // The file that next() returned needs a look first (it came without one): it goes back to the
    // front, and the queue is free.
    void look_again();

    // The file that next() returned hangs, although its look was answered (its share went silent
    // since `since_us`): it goes back to the front as a file that is silent since then, late, and
    // the queue is free. looked() with its ticket brings it back when it goes on.
    void set_aside(std::int64_t since_us);

    // True while an answered file waits only for the answers of files before it.
    bool held_back() const;

    // True while an answered file waits, whatever for: also for the one that runs.
    bool answered_waits() const;

    // Calls every file late that holds an answered one back.
    void go_past();

    // Calls every file late whose look began `limit_us` or longer before `now_us`, and with
    // kMostLooks on their way those that wait for a look too. Returns the paths that it has not
    // returned before.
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
        OpenTurn turn;
        State state = State::Waiting;
        std::int64_t began_us = 0; // Looking: when the look began
        bool told = false;         // overdue() has returned it
        bool shares = false;       // Looking: another entry's look is its look too
        bool again = false;        // Look::again
    };

    // The looks on their way that need a thread: all of them, or only those not told.
    std::size_t threads(bool all) const;

    std::deque<Entry> entries_; // in the order they were asked for
    std::unique_ptr<OpenTurn> current_;
    std::uint64_t next_ticket_ = 1;
};

} // namespace vermilion
