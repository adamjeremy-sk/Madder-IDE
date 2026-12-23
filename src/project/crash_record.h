// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The record that the IDE's crash handler writes down its crash pipe and the guard reads: the
// signal, where it struck and the raw return addresses of the call stack, in one fixed layout.

#pragma once

#include <climits>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <type_traits>

#include "core/result.h"

namespace vermilion {

// The most return addresses a record holds.
inline constexpr std::size_t kCrashFrames = 64;
// The record's first 8 bytes: "VCRASH1" and a NUL.
inline constexpr char kCrashMagic[8] = {'V', 'C', 'R', 'A', 'S', 'H', '1', '\0'};
// The only version of the record so far.
inline constexpr std::uint32_t kCrashVersion = 1;
// The signals the crash handler catches, and the only ones a record may name.
inline constexpr int kCrashSignals[] = {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT};

// A crash as the handler saw it, written with one write() of the whole struct and read as such.
// Its fields leave no padding between them, so the IDE and the guard of one build read the same
// bytes the same way. Nothing in it comes from the project's memory or text: the addresses are
// where code was running, not what it held.
struct CrashRecord {
    char magic[8];                      // kCrashMagic
    std::uint32_t version;              // kCrashVersion
    std::int32_t signal;                // one of kCrashSignals
    std::int32_t code;                  // the signal's si_code
    std::uint32_t frame_count;          // 0 (the handler's first record) to kCrashFrames
    std::uint64_t fault_address;        // si_addr when the kernel raised it (si_code > 0), else 0
    std::uint64_t frames[kCrashFrames]; // the return addresses, the innermost first
};

static_assert(sizeof(CrashRecord) == 8 + 4 * 4 + 8 + 8 * kCrashFrames, "no padding");
static_assert(std::is_trivially_copyable_v<CrashRecord>, "written and read as bytes");
// A write of at most PIPE_BUF bytes to a pipe is never split, so a record arrives whole or not
// at all, whatever else the pipe holds.
static_assert(sizeof(CrashRecord) <= PIPE_BUF / 4, "well under PIPE_BUF");

// The record in `bytes`, which must be exactly one record's size, start with kCrashMagic, be of
// version 1, hold a frame count of 0 to kCrashFrames (the handler writes a record with none before
// it unwinds the stack, then the whole one), and name one of kCrashSignals; anything else is
// refused. The frames past the count are returned as they came and mean nothing. An
// error reads "Refused a crash record: REASON", REASON saying which check failed, such as "it is
// 12 bytes, not 544"; it never quotes the record's bytes.
Result<CrashRecord> parse_crash_record(std::string_view bytes);

} // namespace vermilion
