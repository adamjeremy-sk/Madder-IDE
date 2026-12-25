// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// How long ago this process started, for the start-up lines, and the switch
// that turns the start-up warm-ups off for a measurement.

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace vermilion {

// The start of a process in clock ticks after the machine booted: field 22 of the text of
// /proc/<pid>/stat. Field 2, the program's name in brackets, may itself hold spaces and brackets,
// so the fields are counted from the last ')' of the text: field 3 is the first word after it.
// The words are separated by spaces and newlines. Nothing when the text has no ')', when fewer
// than 20 words follow it, or when field 22 is not made of the digits 0 to 9 alone or does not
// fit in 64 bits.
std::optional<std::uint64_t> parse_start_ticks(std::string_view stat);

// The whole milliseconds from a start `ticks` clock ticks after boot, at `ticks_per_second` ticks
// a second, until `now_us` microseconds after boot. Nothing when ticks_per_second is not between
// 1 and 1,000,000, or when the start comes after `now_us` (a negative `now_us` included). Never
// overflows, whatever `ticks` is.
std::optional<std::int64_t> ms_since_start(std::uint64_t ticks, long ticks_per_second,
                                           std::int64_t now_us);

// How many milliseconds ago this process started: parse_start_ticks of /proc/self/stat (read on
// the first call only), the system's clock ticks a second and the boot clock (CLOCK_BOOTTIME).
// The start is known only to the clock tick, 10 ms at 100 ticks a second. Nothing when one of
// them cannot be read.
std::optional<std::int64_t> process_age_ms();

// A start-up line: "Start: " `what` " at " the age " ms", for example
// "Start: first frame at 210 ms", or "Start: " `what` " at an unknown time" without an age.
std::string start_line(std::string_view what, std::optional<std::int64_t> age_ms);

// The environment variable that turns the warm-ups off, to measure the start without them.
inline constexpr char kNoWarmupsVariable[] = "VERMILION_NO_WARMUPS";

// Whether a value of kNoWarmupsVariable turns the warm-ups off: any value but none (null), the
// empty text and "0".
bool warmups_off(const char* value);

} // namespace vermilion
