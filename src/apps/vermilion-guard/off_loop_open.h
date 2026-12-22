// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Opening a display's connection on a thread of its own with a time limit: a display named by a
// program of the same person may accept and never answer, and the main loop must never wait.

#pragma once

#include <functional>
#include <memory>
#include <string>

typedef struct _GSource GSource;

namespace vermilion {

// How long a display has to answer its opening before the source is given up.
inline constexpr int kDisplayOpenMs = 5000;

// What an opening made: a connection, which whoever takes it owns, or why there is none.
struct OpenedHandle {
    void* handle = nullptr; // null when the opening failed
    int code = 0;           // a number that goes with it (X11: XInput's major opcode)
    std::string refusal;    // when there is no handle: why, in a plain sentence
};

// Closes a handle that came too late, on a thread of its own.
using CloseHandle = void (*)(void* handle);

// Runs `close` on `handle` on a thread of its own (detached), so that a display that stopped
// answering cannot hold the main loop while it is closed.
void close_off_loop(CloseHandle close, void* handle);

// One opening on a thread of its own (detached; never GTask's pool, which the lock's work uses, so
// openings that wait never hold that work back: R1d-8). Used from one thread, whose default main
// context at start() gets the answer. Destroying the object gives the opening up: a handle that
// comes after is closed through close_off_loop() and nothing is told. A worker that never returns
// keeps its thread for ever, but nothing waits for it.
class OffLoopOpen {
public:
    // Runs on the worker; it must use only what it holds itself (captured by value).
    using Open = std::function<OpenedHandle()>;
    // Comes once, on the main loop, never from inside start(): the handle, or, when `limit_ms`
    // passed first, no handle and `late_refusal`. It may destroy this object.
    using Done = std::function<void(const OpenedHandle& opened)>;

    OffLoopOpen() = default;
    ~OffLoopOpen();
    OffLoopOpen(const OffLoopOpen&) = delete;
    OffLoopOpen& operator=(const OffLoopOpen&) = delete;

    // Starts `open` on a thread of its own, once.
    void start(Open open, CloseHandle close, int limit_ms, std::string late_refusal, Done done);

private:
    struct Job;
    struct Callbacks;
    friend struct Callbacks;

    void finish(const OpenedHandle& opened);

    std::shared_ptr<Job> job_; // shared with the worker's task; its owner is cut when given up
    GSource* timer_ = nullptr;
    std::string late_refusal_;
    Done done_;
};

} // namespace vermilion
