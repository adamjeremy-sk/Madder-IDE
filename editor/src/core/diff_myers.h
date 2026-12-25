// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The diff of two runs of numbered lines: linear-space Myers with a cap and a shared step budget.

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <vector>

namespace vermilion {

// The number the diff engine gives a line: equal lines have equal numbers, different lines
// different ones. The search sees only these numbers, never the text.
using LineNumber = std::uint32_t;

// The part of a vector of line numbers that one call looks at: begin, up to but not including end.
struct LineRange {
    std::size_t begin = 0;
    std::size_t end = 0;
};

// A stretch of lines that both sides keep: a[a_begin + i] equals b[b_begin + i] for every i below
// length. The positions count from the start of the whole vector, not of the range.
struct MatchRun {
    std::size_t a_begin = 0;
    std::size_t b_begin = 0;
    std::size_t length = 0;
};

// The unit of work. One step is one comparison of a line of `a` with a line of `b` (a few
// nanoseconds in an optimised build). Steps are counted, never timed, so the same input gives the
// same result on every machine.
inline constexpr std::uint64_t kMyersStepLimit = 200000000;

// Before a step, when `work.used` is a positive multiple of this many steps, `work.cancelled` is
// asked (if set): a fraction of a millisecond of work.
inline constexpr std::uint64_t kMyersCancelInterval = 65536;

// A cap that never stops anything.
inline constexpr std::size_t kMyersNoCap = std::numeric_limits<std::size_t>::max();

// The work that searches may do together: the caller keeps one for a whole comparison and passes
// it to every search, so `used` adds up.
struct MyersWork {
    std::uint64_t limit = kMyersStepLimit; // the most steps allowed in all
    std::uint64_t used = 0;                // the steps taken so far
    std::function<bool()> cancelled;       // asked now and then: true means stop; may be empty
};

enum class MyersStatus {
    Done,               // `runs` and `distance` are the answer
    TooManyDifferences, // more than `cap` lines differ: no answer
    BudgetUsedUp,       // a step was needed and `work.used` had reached `work.limit`: no answer
    Cancelled,          // `work.cancelled` returned true (a spent budget wins): no answer
};

struct MyersResult {
    MyersStatus status = MyersStatus::Done;
    // Only for Done. The lines both sides keep, in order; no run is empty and none touches the
    // one before it (a run that continues it is part of it).
    std::vector<MatchRun> runs;
    // Only for Done. The lines of `a` that are not kept plus the lines of `b` that are not kept.
    std::size_t distance = 0;
};

// The smallest edit script between a[a_range] and b[b_range]: `distance` is the least possible,
// and the same script is always chosen for the same input. A range that is not inside its vector
// is cut to it (its end to the size, then its begin to its end). `cap` is the most differing
// lines the caller wants: when the least `distance` is above it the status is TooManyDifferences
// (a `cap` of 0 accepts only equal ranges). Steps are added to `work.used`; when it has reached
// `work.limit` and one more step is needed, the status is BudgetUsedUp. With a status other than
// Done, `runs` is empty and `distance` is 0.
MyersResult myers_diff(const std::vector<LineNumber>& a, LineRange a_range,
                       const std::vector<LineNumber>& b, LineRange b_range, std::size_t cap,
                       MyersWork& work);

} // namespace vermilion
