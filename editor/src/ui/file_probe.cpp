// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Opens a file through RegularFile on a worker thread, feeds every 64 KiB block to the scanner and
// keeps it; the main loop looks at the progress on a timer.

#include "ui/file_probe.h"

#include <algorithm>
#include <functional>
#include <utility>
#include <vector>

#include "core/regular_file.h"
#include "core/result.h"

namespace vermilion::ui {

namespace {

constexpr std::size_t kBlockSize = 64 * 1024;

// A probe that failed: no scan, only the reason.
FileProbe::Result failure(const std::string& error) {
    FileProbe::Result result;
    result.error = error;
    return result;
}

} // namespace

FileProbe::FileProbe(const std::string& path, Callbacks callbacks, unsigned progress_ms,
                     std::function<void()> first, std::uint64_t limit, unsigned settle_ms)
    : callbacks_(std::move(callbacks)), progress_(std::make_shared<Progress>()),
      progress_ms_(progress_ms) {
    ticker_.start(progress_ms_, [this] { tick(); });
    std::shared_ptr<Progress> progress = progress_;
    scope_.run<Result>(
        [path, progress, first = std::move(first), limit, settle_ms](const CancelCheck& cancelled) {
            if (first) {
                first();
            }
            return read_file(path, limit, settle_ms, *progress, cancelled);
        },
        [this](Result result) { finish(std::move(result)); }, BackgroundPriority::Own);
}

FileProbe::~FileProbe() = default;

// The bytes are kept in one string of the size the file had at the open, so it is not copied as
// it grows; a file that shrank while it was read keeps only what was read.
FileProbe::Result FileProbe::read_file(const std::string& path, std::uint64_t limit,
                                       unsigned settle_ms, Progress& progress,
                                       const CancelCheck& cancelled) {
    RegularFile file;
    Status opened = file.open(path);
    if (!opened.is_ok()) {
        return failure(opened.error().message);
    }
    if (file.size() > limit) {
        Result result = failure("Too large: " + path);
        result.too_large = true;
        return result;
    }
    progress.open.store(true);
    progress.total.store(file.size());
    auto bytes = std::make_shared<std::string>();
    bytes->reserve(static_cast<std::size_t>(file.size()));
    TextScanner scanner;
    std::vector<char> block(kBlockSize);
    while (!cancelled()) {
        vermilion::Result<std::size_t> n = file.read(block.data(), block.size());
        if (!n.is_ok()) {
            return failure(n.error().message);
        }
        if (n.value() == 0) {
            Result result;
            result.ok = true;
            result.scan = scanner.finish();
            result.scan.bytes = std::move(bytes);
            result.scan.mtime_us = file.mtime_us();
            g_usleep(settle_ms * 1000UL);
            result.changed = file.changed_since_open();
            return result;
        }
        scanner.feed(block.data(), n.value());
        bytes->append(block.data(), n.value());
        progress.read.fetch_add(n.value());
    }
    // Cancelled: this answer is never handed back, since the scope is gone.
    return failure("cancelled");
}

std::uint64_t FileProbe::progress() const {
    return progress_->read.load() + (progress_->open.load() ? 1 : 0);
}

int FileProbe::percent_of(std::uint64_t read, std::uint64_t total) {
    if (total == 0) {
        return 0;
    }
    return static_cast<int>(std::min<std::uint64_t>(100, read * 100 / total));
}

// The timer is started again before the callback, so it keeps running whatever the callback does.
void FileProbe::tick() {
    ticker_.start(progress_ms_, [this] { tick(); });
    const std::uint64_t total = progress_->total.load();
    if (total == 0) {
        return;
    }
    const int percent = percent_of(progress_->read.load(), total);
    if (percent != percent_) {
        percent_ = percent;
        callbacks_.progress(percent);
    }
}

// The callback may destroy this object, so it runs last, from a local copy.
void FileProbe::finish(Result result) {
    ticker_.stop();
    std::function<void(const Result&)> finished = std::move(callbacks_.finished);
    finished(result);
}

} // namespace vermilion::ui
