// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The crash pipe read in the main loop in whole records, the last one kept.

#include "apps/vermilion-guard/crash_reader.h"

#include <fcntl.h>
#include <glib-unix.h>
#include <glib.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <utility>

namespace vermilion {

namespace {

constexpr std::size_t kRecordSize = sizeof(CrashRecord);
constexpr std::size_t kReadSize = 4 * kRecordSize;
constexpr std::size_t kReadsAtOnce = 16;
constexpr std::string_view kMark(kCrashMagic, sizeof kCrashMagic);

// The record at the start of `bytes` when they start with the mark, hold a whole record, no other
// mark starts inside it, and it parses.
std::optional<CrashRecord> record_at_front(std::string_view bytes) {
    if (bytes.size() < kRecordSize || bytes.substr(0, kMark.size()) != kMark ||
        bytes.find(kMark, 1) < kRecordSize) {
        return std::nullopt;
    }
    Result<CrashRecord> record = parse_crash_record(bytes.substr(0, kRecordSize));
    return record ? std::optional<CrashRecord>(record.value()) : std::nullopt;
}

} // namespace

void CrashBytes::add(std::string_view bytes) {
    pending_.append(bytes);
    const std::string_view all(pending_);
    std::size_t at = 0; // what comes before it is done with
    for (;;) {
        const std::size_t mark = all.find(kMark, at);
        if (mark == std::string_view::npos) { // keep what may be the start of a mark
            at = std::max(at, all.size() - std::min(all.size(), kMark.size() - 1));
            break;
        }
        at = mark;
        const std::size_t inside = all.find(kMark, at + 1);
        if (inside != std::string_view::npos && inside - at < kRecordSize) {
            at = inside; // a write cut short: a record starts at the next mark
            continue;
        }
        if (all.size() - at < kRecordSize + kMark.size() - 1) {
            break; // its end, or a mark that starts inside it, may still come
        }
        const std::optional<CrashRecord> record = record_at_front(all.substr(at));
        if (record) {
            last_ = record;
        }
        at += record ? kRecordSize : 1; // a mark that leads nothing: past it
    }
    pending_.erase(0, at);
}

std::optional<CrashRecord> CrashBytes::last() const {
    const std::optional<CrashRecord> waiting = record_at_front(pending_);
    return waiting ? waiting : last_;
}

struct CrashReader::Callbacks {
    static gboolean readable(int, GIOCondition, gpointer data) {
        auto* reader = static_cast<CrashReader*>(data);
        if (reader->read_now(kReadsAtOnce * kReadSize)) {
            return G_SOURCE_CONTINUE;
        }
        reader->stop();
        return G_SOURCE_REMOVE;
    }
};

CrashReader::CrashReader(GuardFd pipe) : pipe_(std::move(pipe)) {
    const int flags = ::fcntl(pipe_.get(), F_GETFL);
    if (flags < 0 || ::fcntl(pipe_.get(), F_SETFL, flags | O_NONBLOCK) != 0) {
        pipe_.reset(); // never read a pipe that could make the main loop wait
        return;
    }
    source_ = g_unix_fd_source_new(pipe_.get(), static_cast<GIOCondition>(G_IO_IN | G_IO_HUP));
    g_source_set_callback(source_, G_SOURCE_FUNC(Callbacks::readable), this, nullptr);
    g_source_attach(source_, g_main_context_get_thread_default());
}

CrashReader::~CrashReader() {
    stop();
}

std::optional<CrashRecord> CrashReader::last_record() {
    // All that the pipe can hold now, and no more: a program the IDE forked may still be writing.
    const int holds = pipe_.get() >= 0 ? ::fcntl(pipe_.get(), F_GETPIPE_SZ) : 0;
    if (pipe_.get() >= 0 && !read_now(static_cast<std::size_t>(std::max(holds, 0)))) {
        stop();
    }
    return bytes_.last();
}

bool CrashReader::read_now(std::size_t most) {
    char buffer[kReadSize];
    std::size_t taken = 0;
    while (taken < most) {
        const ssize_t got = ::read(pipe_.get(), buffer, sizeof buffer);
        if (got > 0) {
            bytes_.add(std::string_view(buffer, static_cast<std::size_t>(got)));
            taken += static_cast<std::size_t>(got);
        } else if (got < 0 && errno == EINTR) {
            continue;
        } else {
            return got < 0 && errno == EAGAIN; // 0: no writer left
        }
    }
    return true; // the rest at the next turn of the main loop
}

void CrashReader::stop() {
    if (source_ != nullptr) {
        g_source_destroy(source_);
        g_source_unref(source_);
        source_ = nullptr;
    }
    pipe_.reset();
}

} // namespace vermilion
