// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The diff of two runs of numbered lines: linear-space Myers with a cap and a shared step budget.

#include "core/diff_myers.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace vermilion {

namespace {

// The middle snake: the point it passes through, in the slice's own coordinates (x counts lines
// of `a` from its start, y lines of `b`), and the distance of the script that goes through it.
struct Snake {
    std::ptrdiff_t x0 = 0;
    std::ptrdiff_t y0 = 0;
    std::ptrdiff_t x1 = 0;
    std::ptrdiff_t y1 = 0;
    std::size_t distance = 0;
};

// The state one search keeps: the two vectors it borrows, the shared work counter, the cap, the
// status it stopped with, the runs found so far and the two tables `middle` reuses down the
// recursion.
class Search {
public:
    Search(const std::vector<LineNumber>& a, const std::vector<LineNumber>& b, std::size_t cap,
           MyersWork& work)
        : a_(a), b_(b), cap_(cap), work_(work) {}

    // The one place where steps are counted. Compares `most` pairs of lines, forwards (when
    // `back` is false) or backwards, and gives back how many equal pairs it passed. Before every
    // comparison it asks the budget and the cancel question; a stop sets the status and ends the
    // search. With `most` 0 it compares nothing and takes no step.
    template <bool back>
    std::ptrdiff_t counted(std::ptrdiff_t a_pos, std::ptrdiff_t b_pos, std::ptrdiff_t most) {
        std::ptrdiff_t equal = 0;
        for (; most > 0; --most) {
            if (work_.used >= work_.limit) {
                status_ = MyersStatus::BudgetUsedUp;
                break;
            }
            if (work_.used > 0 && work_.used % kMyersCancelInterval == 0 && work_.cancelled &&
                work_.cancelled()) {
                status_ = MyersStatus::Cancelled;
                break;
            }
            ++work_.used;
            const std::ptrdiff_t i = equal;
            const LineNumber av = back ? a_[a_pos - i] : a_[a_pos + i];
            const LineNumber bv = back ? b_[b_pos - i] : b_[b_pos + i];
            if (av != bv) {
                break;
            }
            ++equal;
        }
        return equal;
    }

    // `middle` of Myers' linear-space algorithm: the middle snake of the slice, or none.
    bool middle(std::ptrdiff_t a0, std::ptrdiff_t b0, std::ptrdiff_t n, std::ptrdiff_t m,
                std::ptrdiff_t max_d, Snake& out) {
        const std::ptrdiff_t delta = n - m;
        const bool odd = delta & 1;
        const std::ptrdiff_t offset = max_d + 1;
        const std::size_t need = static_cast<std::size_t>(2 * max_d + 3);
        if (forward_.size() < need) {
            forward_.assign(need, 0);
            backward_.assign(need, 0);
        }
        forward_[offset + 1] = 0;
        backward_[offset + 1] = 0;
        for (std::ptrdiff_t d = 0; d <= max_d; ++d) {
            for (std::ptrdiff_t k = -d; k <= d; k += 2) {
                std::ptrdiff_t x0;
                if (k == -d || (k != d && forward_[offset + k - 1] < forward_[offset + k + 1])) {
                    x0 = forward_[offset + k + 1];
                } else {
                    x0 = forward_[offset + k - 1] + 1;
                }
                std::ptrdiff_t x = x0;
                std::ptrdiff_t y = x0 - k;
                if (x < n && y < m) {
                    const std::ptrdiff_t most = std::min(n - x, m - y);
                    const std::ptrdiff_t e = counted<false>(a0 + x, b0 + y, most);
                    if (status_ != MyersStatus::Done) {
                        return false;
                    }
                    x += e;
                    y += e;
                }
                forward_[offset + k] = x;
                if (odd) {
                    const std::ptrdiff_t c = delta - k;
                    if (c >= -(d - 1) && c <= d - 1 && x + backward_[offset + c] >= n) {
                        out.x0 = x0;
                        out.y0 = x0 - k;
                        out.x1 = x;
                        out.y1 = x - k;
                        out.distance = static_cast<std::size_t>(2 * d - 1);
                        return true;
                    }
                }
            }
            for (std::ptrdiff_t k = -d; k <= d; k += 2) {
                std::ptrdiff_t x0;
                if (k == -d || (k != d && backward_[offset + k - 1] < backward_[offset + k + 1])) {
                    x0 = backward_[offset + k + 1];
                } else {
                    x0 = backward_[offset + k - 1] + 1;
                }
                std::ptrdiff_t x = x0;
                std::ptrdiff_t y = x0 - k;
                if (x < n && y < m) {
                    const std::ptrdiff_t most = std::min(n - x, m - y);
                    const std::ptrdiff_t e = counted<true>(a0 + n - 1 - x, b0 + m - 1 - y, most);
                    if (status_ != MyersStatus::Done) {
                        return false;
                    }
                    x += e;
                    y += e;
                }
                backward_[offset + k] = x;
                if (!odd) {
                    const std::ptrdiff_t c = delta - k;
                    if (c >= -d && c <= d && x + forward_[offset + c] >= n) {
                        out.x0 = n - x;
                        out.y0 = m - y;
                        out.x1 = n - x0;
                        out.y1 = m - (x0 - k);
                        out.distance = static_cast<std::size_t>(2 * d);
                        return true;
                    }
                }
            }
        }
        return false;
    }

    // The recursive solve of a[a0, a1) against b[b0, b1), absolute positions.
    void solve(std::ptrdiff_t a0, std::ptrdiff_t a1, std::ptrdiff_t b0, std::ptrdiff_t b1) {
        const std::ptrdiff_t n0 = a1 - a0;
        const std::ptrdiff_t m0 = b1 - b0;
        const std::ptrdiff_t p = counted<false>(a0, b0, std::min(n0, m0));
        if (status_ != MyersStatus::Done) {
            return;
        }
        add_run(a0, b0, p);
        a0 += p;
        b0 += p;
        const std::ptrdiff_t n1 = a1 - a0;
        const std::ptrdiff_t m1 = b1 - b0;
        const std::ptrdiff_t q = counted<true>(a1 - 1, b1 - 1, std::min(n1, m1));
        if (status_ != MyersStatus::Done) {
            return;
        }
        a1 -= q;
        b1 -= q;
        const std::ptrdiff_t n = a1 - a0;
        const std::ptrdiff_t m = b1 - b0;
        if (n > 0 && m > 0) {
            const std::ptrdiff_t by_size = (n + m + 1) / 2;
            const std::size_t half_cap = cap_ / 2 + cap_ % 2;
            const std::ptrdiff_t rounds = (half_cap < static_cast<std::size_t>(by_size))
                                              ? static_cast<std::ptrdiff_t>(half_cap)
                                              : by_size;
            Snake snake;
            if (!middle(a0, b0, n, m, rounds, snake)) {
                if (status_ == MyersStatus::Done) {
                    status_ = MyersStatus::TooManyDifferences;
                }
                return;
            }
            if (snake.distance > cap_) {
                status_ = MyersStatus::TooManyDifferences;
                return;
            }
            solve(a0, a0 + snake.x0, b0, b0 + snake.y0);
            if (status_ != MyersStatus::Done) {
                return;
            }
            add_run(a0 + snake.x0, b0 + snake.y0, snake.x1 - snake.x0);
            solve(a0 + snake.x1, a1, b0 + snake.y1, b1);
        }
        add_run(a1, b1, q);
    }

    void add_run(std::size_t a_begin, std::size_t b_begin, std::size_t length) {
        if (length == 0) {
            return;
        }
        if (!runs_.empty()) {
            MatchRun& last = runs_.back();
            if (last.a_begin + last.length == a_begin && last.b_begin + last.length == b_begin) {
                last.length += length;
                return;
            }
        }
        runs_.push_back({a_begin, b_begin, length});
    }

    const std::vector<MatchRun>& runs() const { return runs_; }
    MyersStatus status() const { return status_; }

private:
    const std::vector<LineNumber>& a_;
    const std::vector<LineNumber>& b_;
    std::size_t cap_;
    MyersWork& work_;
    MyersStatus status_ = MyersStatus::Done;
    std::vector<MatchRun> runs_;
    std::vector<std::ptrdiff_t> forward_;
    std::vector<std::ptrdiff_t> backward_;
};

} // namespace

MyersResult myers_diff(const std::vector<LineNumber>& a, LineRange a_range,
                       const std::vector<LineNumber>& b, LineRange b_range, std::size_t cap,
                       MyersWork& work) {
    std::size_t a_begin = a_range.begin;
    std::size_t a_end = a_range.end;
    std::size_t b_begin = b_range.begin;
    std::size_t b_end = b_range.end;
    if (a_end > a.size()) {
        a_end = a.size();
    }
    if (a_begin > a_end) {
        a_begin = a_end;
    }
    if (b_end > b.size()) {
        b_end = b.size();
    }
    if (b_begin > b_end) {
        b_begin = b_end;
    }
    const std::size_t n = a_end - a_begin;
    const std::size_t m = b_end - b_begin;
    MyersResult result;
    if (n > m ? n - m > cap : m - n > cap) {
        result.status = MyersStatus::TooManyDifferences;
        return result;
    }
    Search search(a, b, cap, work);
    search.solve(static_cast<std::ptrdiff_t>(a_begin), static_cast<std::ptrdiff_t>(a_end),
                 static_cast<std::ptrdiff_t>(b_begin), static_cast<std::ptrdiff_t>(b_end));
    result.status = search.status();
    if (result.status != MyersStatus::Done) {
        return result;
    }
    result.runs = search.runs();
    std::size_t kept = 0;
    for (const MatchRun& run : result.runs) {
        kept += run.length;
    }
    result.distance = n + m - 2 * kept;
    return result;
}

} // namespace vermilion
