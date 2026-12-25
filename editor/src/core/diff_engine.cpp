// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The diff of two texts: numbered lines, common ends, anchors, then Myers on each gap.

#include "core/diff_engine.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

#include "core/text_lines.h"

namespace vermilion {

namespace {

// The number of lines in a text: its newlines, plus one more if it is not empty and does not end
// in a newline.
std::size_t count_lines(std::string_view text) {
    std::size_t lines = 0;
    for (const char c : text) {
        if (c == '\n') {
            ++lines;
        }
    }
    if (!text.empty() && text.back() != '\n') {
        ++lines;
    }
    return lines;
}

// The engine of one comparison: it borrows the two texts, numbers their lines, finds the common
// ends and the anchors, and searches each gap with the shared Myers work.
class Engine {
public:
    Engine(std::string_view a, std::string_view b, const DiffLimits& limits,
           const std::function<bool()>& cancelled)
        : a_(a), b_(b), gap_cap_(limits.gap_cap), cancelled_(cancelled) {
        work_.limit = limits.step_limit;
        work_.cancelled = cancelled;
    }

    DiffResult run() {
        DiffResult result;
        if (a_ == b_) {
            result.identical = true;
            const std::size_t lines = count_lines(a_);
            result.a_lines = lines;
            result.b_lines = lines;
            if (lines > 0) {
                blocks_.push_back({BlockKind::Same, 0, lines, 0, lines, false});
            }
            result.blocks = std::move(blocks_);
            result.status = DiffStatus::Done;
            result.steps = 0;
            return result;
        }
        if (cancelled_ && cancelled_()) {
            result.status = DiffStatus::Cancelled;
            return result;
        }
        if (!number()) {
            result.status = DiffStatus::Cancelled;
            result.steps = work_.used;
            return result;
        }
        result.a_lines = a_num_.size();
        result.b_lines = b_num_.size();
        compare();
        if (stop_) {
            result.status = DiffStatus::Cancelled;
            result.steps = work_.used;
            return result;
        }
        result.blocks = std::move(blocks_);
        result.status = DiffStatus::Done;
        result.steps = work_.used;
        return result;
    }

private:
    // Number the lines of both texts into a_num_ and b_num_, sharing one table of line numbers.
    // Asks the cancel question once for every kDiffCancelLines lines; returns false when it stops.
    bool number() {
        auto one = [this](std::string_view text, std::vector<LineNumber>& out) {
            std::size_t pos = 0;
            while (pos < text.size()) {
                const std::size_t newline = text.find('\n', pos);
                const std::size_t end =
                    newline == std::string_view::npos ? text.size() : newline + 1;
                const std::string_view line = text.substr(pos, end - pos);
                const auto inserted = numbers_.try_emplace(line, next_number_);
                if (inserted.second) {
                    ++next_number_;
                }
                out.push_back(inserted.first->second);
                ++since_ask_;
                if (since_ask_ >= kDiffCancelLines) {
                    since_ask_ = 0;
                    if (cancelled_ && cancelled_()) {
                        return false;
                    }
                }
                pos = end;
            }
            return true;
        };
        if (!one(a_, a_num_)) {
            return false;
        }
        return one(b_, b_num_);
    }

    // The comparison on the two numbered vectors: the common ends, then the middle.
    void compare() {
        const std::size_t n = a_num_.size();
        const std::size_t m = b_num_.size();
        std::size_t start = 0;
        while (start < n && start < m && a_num_[start] == b_num_[start]) {
            ++start;
        }
        std::size_t tail = 0;
        while (tail < n - start && tail < m - start &&
               a_num_[n - 1 - tail] == b_num_[m - 1 - tail]) {
            ++tail;
        }
        emit(BlockKind::Same, 0, start, 0, start, false);
        compare_middle(start, n - tail, start, m - tail);
        emit(BlockKind::Same, n - tail, n, m - tail, m, false);
    }

    // Add a block, dropping it when it is empty on both sides and growing the last block when it
    // is of the same kind.
    void emit(BlockKind kind, std::size_t a0, std::size_t a1, std::size_t b0, std::size_t b1,
              bool limited) {
        if (a0 == a1 && b0 == b1) {
            return;
        }
        if (!blocks_.empty() && blocks_.back().kind == kind) {
            DiffBlock& last = blocks_.back();
            last.a_end = a1;
            last.b_end = b1;
            last.limited = last.limited || limited;
            return;
        }
        blocks_.push_back({kind, a0, a1, b0, b1, limited});
    }

    // The middle slice a[a0, a1) against b[b0, b1): its anchors, and a search of each gap.
    void compare_middle(std::size_t a0, std::size_t a1, std::size_t b0, std::size_t b1) {
        if (a0 == a1 || b0 == b1) {
            emit(BlockKind::Changed, a0, a1, b0, b1, false);
            return;
        }
        const std::vector<std::pair<std::size_t, std::size_t>> anchors = anchors_of(a0, a1, b0, b1);
        std::size_t ca = a0;
        std::size_t cb = b0;
        for (const std::pair<std::size_t, std::size_t>& anchor : anchors) {
            compare_gap(ca, anchor.first, cb, anchor.second);
            if (stop_) {
                return;
            }
            emit(BlockKind::Same, anchor.first, anchor.first + 1, anchor.second, anchor.second + 1,
                 false);
            ca = anchor.first + 1;
            cb = anchor.second + 1;
        }
        compare_gap(ca, a1, cb, b1);
    }

    // The anchors of the slice: the lines found once on each side, in the longest chain in order.
    std::vector<std::pair<std::size_t, std::size_t>> anchors_of(std::size_t a0, std::size_t a1,
                                                                std::size_t b0, std::size_t b1) {
        // Per line number: how often it occurs on each side and its last position in b.
        struct Seen {
            std::size_t in_a = 0;
            std::size_t in_b = 0;
            std::size_t b_pos = 0;
        };
        std::unordered_map<LineNumber, Seen> seen;
        seen.reserve(a1 - a0);
        for (std::size_t i = a0; i < a1; ++i) {
            ++seen[a_num_[i]].in_a;
        }
        for (std::size_t j = b0; j < b1; ++j) {
            auto found = seen.find(b_num_[j]);
            if (found != seen.end()) {
                ++found->second.in_b;
                found->second.b_pos = j;
            }
        }
        std::vector<std::pair<std::size_t, std::size_t>> candidates;
        for (std::size_t i = a0; i < a1; ++i) {
            const Seen& s = seen.find(a_num_[i])->second;
            if (s.in_a == 1 && s.in_b == 1) {
                candidates.emplace_back(i, s.b_pos);
            }
        }
        return longest_chain(candidates);
    }

    // The longest subsequence of the candidates whose b positions strictly increase: the patience
    // sorting of the longest increasing subsequence, in the candidates' order.
    std::vector<std::pair<std::size_t, std::size_t>>
    longest_chain(const std::vector<std::pair<std::size_t, std::size_t>>& candidates) {
        if (candidates.empty()) {
            return {};
        }
        std::vector<std::size_t> ends;
        std::vector<std::size_t> before(candidates.size(), static_cast<std::size_t>(-1));
        for (std::size_t i = 0; i < candidates.size(); ++i) {
            const std::size_t b = candidates[i].second;
            auto it = std::lower_bound(ends.begin(), ends.end(), b,
                                       [&](std::size_t value, std::size_t target) {
                                           return candidates[value].second < target;
                                       });
            const std::size_t index = static_cast<std::size_t>(it - ends.begin());
            if (it != ends.end()) {
                *it = i;
            } else {
                ends.push_back(i);
            }
            before[i] = index > 0 ? ends[index - 1] : static_cast<std::size_t>(-1);
        }
        std::vector<std::pair<std::size_t, std::size_t>> chain;
        for (std::size_t i = ends.back(); i != static_cast<std::size_t>(-1); i = before[i]) {
            chain.push_back(candidates[i]);
        }
        std::reverse(chain.begin(), chain.end());
        return chain;
    }

    // A gap a[a0, a1) against b[b0, b1) between two anchors (or the slice's own ends). A side that
    // is empty is a pure insertion or deletion: one Changed block, never limited, nothing to
    // search.
    void compare_gap(std::size_t a0, std::size_t a1, std::size_t b0, std::size_t b1) {
        if (a0 == a1 || b0 == b1) {
            emit(BlockKind::Changed, a0, a1, b0, b1, false);
            return;
        }
        if (budget_used_up_) {
            emit(BlockKind::Changed, a0, a1, b0, b1, true);
            return;
        }
        const MyersResult result = myers_diff(a_num_, {a0, a1}, b_num_, {b0, b1}, gap_cap_, work_);
        if (result.status == MyersStatus::Cancelled) {
            stop_ = true;
            return;
        }
        if (result.status != MyersStatus::Done) {
            if (result.status == MyersStatus::BudgetUsedUp) {
                budget_used_up_ = true;
            }
            emit(BlockKind::Changed, a0, a1, b0, b1, true);
            return;
        }
        std::size_t ca = a0;
        std::size_t cb = b0;
        for (const MatchRun& run : result.runs) {
            emit(BlockKind::Changed, ca, run.a_begin, cb, run.b_begin, false);
            emit(BlockKind::Same, run.a_begin, run.a_begin + run.length, run.b_begin,
                 run.b_begin + run.length, false);
            ca = run.a_begin + run.length;
            cb = run.b_begin + run.length;
        }
        emit(BlockKind::Changed, ca, a1, cb, b1, false);
    }

    std::string_view a_;
    std::string_view b_;
    std::size_t gap_cap_;
    std::function<bool()> cancelled_;
    MyersWork work_;
    std::unordered_map<std::string_view, LineNumber> numbers_;
    std::vector<LineNumber> a_num_;
    std::vector<LineNumber> b_num_;
    std::vector<DiffBlock> blocks_;
    LineNumber next_number_ = 0;
    std::size_t since_ask_ = 0;
    bool budget_used_up_ = false;
    bool stop_ = false;
};

} // namespace

DiffResult diff_texts(std::string_view a, std::string_view b, const DiffLimits& limits,
                      const std::function<bool()>& cancelled) {
    Engine engine(a, b, limits, cancelled);
    return engine.run();
}

namespace {

// Appends a block, moved by the lines before it; one that goes on from the last is part of it.
void append_block(std::vector<DiffBlock>& blocks, DiffBlock block, std::size_t a, std::size_t b) {
    block.a_begin += a;
    block.a_end += a;
    block.b_begin += b;
    block.b_end += b;
    if (!blocks.empty() && blocks.back().kind == block.kind && blocks.back().place == kNoPlace &&
        block.place == kNoPlace) {
        blocks.back().a_end = block.a_end;
        blocks.back().b_end = block.b_end;
        blocks.back().limited = blocks.back().limited || block.limited;
        return;
    }
    blocks.push_back(block);
}

} // namespace

DiffResult diff_around(std::string_view a, std::string_view b, const std::vector<DiffPlace>& places,
                       const DiffLimits& limits, const std::function<bool()>& cancelled) {
    if (places.empty() || a == b) {
        return diff_texts(a, b, limits, cancelled);
    }
    const std::vector<std::size_t> a_starts = line_starts(a);
    const std::vector<std::size_t> b_starts = line_starts(b);
    DiffResult found;
    found.a_lines = a_starts.size() - 1;
    found.b_lines = b_starts.size() - 1;
    std::size_t a_at = 0;
    std::size_t b_at = 0;
    for (std::size_t i = 0; i <= places.size(); ++i) {
        const DiffPlace place = i < places.size() ? places[i]
                                                  : DiffPlace{found.a_lines, found.a_lines,
                                                              found.b_lines, found.b_lines};
        const DiffLimits left{limits.gap_cap,
                              limits.step_limit - std::min(limits.step_limit, found.steps)};
        const DiffResult between =
            diff_texts(lines_of(a, a_starts, a_at, place.a_begin),
                       lines_of(b, b_starts, b_at, place.b_begin), left, cancelled);
        if (between.status == DiffStatus::Cancelled) {
            found.status = DiffStatus::Cancelled;
            found.blocks.clear();
            return found;
        }
        found.steps += between.steps;
        for (const DiffBlock& block : between.blocks) {
            append_block(found.blocks, block, a_at, b_at);
        }
        if (place.a_begin != place.a_end || place.b_begin != place.b_end) {
            DiffBlock block;
            const bool same = lines_of(a, a_starts, place.a_begin, place.a_end) ==
                              lines_of(b, b_starts, place.b_begin, place.b_end);
            block.kind = same ? BlockKind::Same : BlockKind::Changed;
            block.place = same ? kNoPlace : i;
            block.a_begin = place.a_begin;
            block.a_end = place.a_end;
            block.b_begin = place.b_begin;
            block.b_end = place.b_end;
            append_block(found.blocks, block, 0, 0);
        }
        a_at = place.a_end;
        b_at = place.b_end;
    }
    return found;
}

} // namespace vermilion
