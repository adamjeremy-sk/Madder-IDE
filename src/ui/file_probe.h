// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Reads a file once, block by block on a worker thread, through a TextScanner before it is opened.

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <string>

#include "core/text_scan.h"
#include "ui/background_task.h"
#include "ui/glib_timer.h"

namespace vermilion::ui {

// Reads a file once through a TextScanner before it is opened or reloaded. The reading runs on a
// worker thread through RegularFile (core/regular_file.h): a FIFO, a device or a folder is refused
// at once with RegularFile's error, nothing waits on it, and the read ends at the size the file
// had when it was opened (LB-3). The thread is the probe's own, so that a share that stops
// answering never holds one of GIO's few (LB-31). The scan keeps every byte read and the file's
// time at the open (ScanResult::bytes and mtime_us), so that the editor can show exactly the bytes
// that were checked, and take their stamp, without reading the file a second time (F1). The main
// loop only looks at the progress now and then. Main thread only.
class FileProbe {
public:
    struct Result {
        bool ok = false;
        ScanResult scan;        // valid when ok
        std::string error;      // the reason, when not ok ("Could not read PATH: REASON")
        bool too_large = false; // not ok: the file has more bytes than the limit
        bool changed = false;   // ok, but somebody wrote the file while it was read
    };

    struct Callbacks {
        // Percent read, only when it changes, looked at every progress_ms while the worker reads;
        // never for an empty file. It must not destroy the probe.
        std::function<void(int)> progress;
        std::function<void(const Result&)> finished; // once; never after this object is gone
    };

    static constexpr std::uint64_t kAnySize = std::numeric_limits<std::uint64_t>::max();

    // How often the main loop looks at the progress, in milliseconds.
    static constexpr unsigned kProgressMs = 100;

    // The percent of `total` that `read` is, rounded down, at most 100; 0 when total is 0.
    static int percent_of(std::uint64_t read, std::uint64_t total);

    // Starts reading the file at path (absolute) on a worker thread. The object may be destroyed
    // at any time, also from `finished`; that cancels the reading (the worker stops before its
    // next block) and no callback runs afterwards. Tests pass a shorter progress_ms, or `first`,
    // which runs on the worker before the file is opened (as a share that does not answer). A
    // file of more than `limit` bytes is not read: Result::too_large. `settle_ms` is how long the
    // worker waits after the last byte before it looks for Result::changed: a program that writes
    // in place empties the file first, and an empty file that was read whole looks like any other.
    FileProbe(const std::string& path, Callbacks callbacks, unsigned progress_ms = kProgressMs,
              std::function<void()> first = {}, std::uint64_t limit = kAnySize,
              unsigned settle_ms = 0);
    ~FileProbe();

    // How far the worker is: the bytes read so far, and one for the open itself. A number that
    // stands still means a disk or a share that does not answer.
    std::uint64_t progress() const;

    FileProbe(const FileProbe&) = delete;
    FileProbe& operator=(const FileProbe&) = delete;

private:
    // What the worker has read: written by the worker only, read by the main thread.
    struct Progress {
        std::atomic<bool> open{false};       // the file is open
        std::atomic<std::uint64_t> total{0}; // the size at the open; 0 before it
        std::atomic<std::uint64_t> read{0};  // bytes read so far
    };

    // The worker's whole job: open, read and scan the file. Runs on the worker thread.
    static Result read_file(const std::string& path, std::uint64_t limit, unsigned settle_ms,
                            Progress& progress, const CancelCheck& cancelled);
    void tick();
    void finish(Result result);

    Callbacks callbacks_;
    std::shared_ptr<Progress> progress_; // shared with the worker
    unsigned progress_ms_;
    int percent_ = -1; // the last percent reported
    GlibTimer ticker_;
    BackgroundScope scope_; // last member: it goes first, so no answer reaches a dead probe
};

} // namespace vermilion::ui
