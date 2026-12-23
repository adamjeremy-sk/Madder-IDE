// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's end of an IDE's crash pipe: read as it fills, in whole records, keeping the last.

#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "project/crash_record.h"
#include "project/guard_protocol.h"

typedef struct _GSource GSource;

namespace vermilion {

// Bytes read from a crash pipe, read as records found by their mark (kCrashMagic). A write of one
// record is never split, so each arrives whole, but bytes out of step may come between them (a
// program the IDE forked that wrote less, or garbage): bytes before a mark are passed over; a
// record that another mark starts inside was cut short, so reading goes on at that mark; a mark
// whose record parse_crash_record() refuses is passed over too. Keeps the last record that parses
// and what has come of the next, never much more than two records' worth. Pure.
class CrashBytes {
public:
    // Takes `bytes`, which follow what came before.
    void add(std::string_view bytes);
    // The last whole record that parsed, the one still waiting for what follows it included once
    // it is whole and no mark starts inside it; none when no record parsed.
    std::optional<CrashRecord> last() const;

private:
    std::optional<CrashRecord> last_;
    std::string pending_; // from a mark on, or the last few bytes, which may start one
};

// Reads the crash pipe `pipe` (the read end Register carried) in the main loop, without waiting,
// as bytes come, so that a pipe that fills can never hold up the IDE's crash handler, and only some
// at each turn of the loop, so that a writer that never stops cannot hold the guard (S3c-2); once
// every write end is closed it stops watching. Whether the IDE crashed is not its to say: the IDE's
// pidfd says when it ended, and last_record() then reads what is left and gives the last whole
// record. Not copyable.
class CrashReader {
public:
    explicit CrashReader(GuardFd pipe);
    ~CrashReader();
    CrashReader(const CrashReader&) = delete;
    CrashReader& operator=(const CrashReader&) = delete;

    // Reads what the pipe holds now (as much as it can hold, whatever is written meanwhile), then
    // the last whole record that came, or none.
    std::optional<CrashRecord> last_record();

private:
    struct Callbacks;

    // Reads without waiting until the pipe is empty or about `most` bytes came; false once no
    // writer is left or it failed.
    bool read_now(std::size_t most);
    void stop();

    GuardFd pipe_;
    GSource* source_ = nullptr;
    CrashBytes bytes_;
};

} // namespace vermilion
