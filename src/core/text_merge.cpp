// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Walks the changes of both versions through the base and takes those that stand alone.

#include "core/text_merge.h"

#include <algorithm>
#include <utility>

#include "core/text_lines.h"

namespace vermilion {

namespace {

// Whether `c` is a byte of a UTF-8 character after its first.
bool is_continuation(char c) {
    return (static_cast<unsigned char>(c) & 0xC0) == 0x80;
}

std::size_t characters_in(std::string_view text) {
    std::size_t count = 0;
    for (const char c : text) {
        count += is_continuation(c) ? 0 : 1;
    }
    return count;
}

// The changed blocks of one version, walked in order, and the place in that version of a line of
// the base that is outside every change.
class Side {
public:
    explicit Side(const DiffResult& diff) {
        for (const DiffBlock& block : diff.blocks) {
            if (block.kind == BlockKind::Changed) {
                changes_.push_back(block);
            }
        }
    }

    // The next change, or nullptr when there is none.
    const DiffBlock* next() const { return at_ < changes_.size() ? &changes_[at_] : nullptr; }

    void pass() {
        past_base_ = changes_[at_].a_end;
        past_own_ = changes_[at_].b_end;
        ++at_;
    }

    // The line of this version that stands for `base_line`, which is at or after the end of the
    // last change passed and not after the start of the next.
    std::size_t own_line(std::size_t base_line) const { return past_own_ + base_line - past_base_; }

private:
    std::vector<DiffBlock> changes_;
    std::size_t at_ = 0;
    std::size_t past_base_ = 0;
    std::size_t past_own_ = 0;
};

} // namespace

MergePlan plan_merge(std::string_view base, std::string_view mine, std::string_view theirs,
                     const DiffLimits& limits, const std::function<bool()>& cancelled,
                     const std::vector<DiffPlace>& open) {
    MergePlan plan;
    const DiffResult to_mine = diff_around(base, mine, open, limits, cancelled);
    if (to_mine.status == DiffStatus::Cancelled) {
        plan.status = DiffStatus::Cancelled;
        return plan;
    }
    const DiffResult to_theirs = diff_texts(base, theirs, limits, cancelled);
    if (to_theirs.status == DiffStatus::Cancelled) {
        plan.status = DiffStatus::Cancelled;
        return plan;
    }
    const std::vector<std::size_t> mine_starts = line_starts(mine);
    const std::vector<std::size_t> their_starts = line_starts(theirs);
    Side own(to_mine);
    Side other(to_theirs);
    // The merged text has so many lines more, or less, than `mine` had up to here.
    std::size_t come = 0;
    std::size_t gone = 0;
    const auto add_place = [&](std::size_t their_begin, std::size_t their_end,
                               std::size_t mine_begin, std::size_t mine_end) {
        plan.places.push_back(
            DiffPlace{their_begin, their_end, mine_begin + come - gone, mine_end + come - gone});
    };
    // Nothing of `theirs` meets the next change of `mine`.
    const auto pass_alone = [&] {
        const DiffBlock block = *own.next();
        if (block.place != kNoPlace) {
            add_place(other.own_line(block.a_begin), other.own_line(block.a_end), block.b_begin,
                      block.b_end);
        }
        own.pass();
    };
    while (const DiffBlock* change = other.next()) {
        // The changes of `mine` that end before this one can no longer meet it.
        while (own.next() != nullptr && own.next()->a_end < change->a_begin) {
            pass_alone();
        }
        // One stretch of the base: this change and every change of either version that overlaps or
        // touches what the stretch holds so far.
        std::size_t begin = change->a_begin;
        if (own.next() != nullptr && own.next()->a_begin <= change->a_end) {
            begin = std::min(begin, own.next()->a_begin);
        }
        const std::size_t mine_begin = own.own_line(begin);
        const std::size_t their_begin = other.own_line(begin);
        std::size_t end = change->a_end;
        other.pass();
        std::size_t changes = 1;
        bool met = false;
        while (true) {
            if (own.next() != nullptr && own.next()->a_begin <= end) {
                end = std::max(end, own.next()->a_end);
                own.pass();
                met = true;
            } else if (other.next() != nullptr && other.next()->a_begin <= end) {
                end = std::max(end, other.next()->a_end);
                other.pass();
                ++changes;
            } else {
                break;
            }
        }
        const std::size_t mine_end = own.own_line(end);
        const std::size_t their_end = other.own_line(end);
        const std::string_view new_lines = lines_of(theirs, their_starts, their_begin, their_end);
        if (!met) {
            plan.edits.push_back(MergeEdit{mine_begin, mine_end, std::string(new_lines)});
            plan.taken += changes;
            come += their_end - their_begin;
            gone += mine_end - mine_begin;
        } else if (lines_of(mine, mine_starts, mine_begin, mine_end) != new_lines) {
            add_place(their_begin, their_end, mine_begin, mine_end);
        }
    }
    while (own.next() != nullptr) {
        pass_alone();
    }
    return plan;
}

std::vector<TextEdit> edits_in_characters(std::string_view original,
                                          const std::vector<MergeEdit>& edits) {
    std::vector<TextEdit> found;
    found.reserve(edits.size());
    std::size_t line = 0;
    std::size_t characters = 0;
    std::size_t at = 0;
    // Goes on to the start of line `wanted`, or to the end of the text.
    const auto go_to = [&](std::size_t wanted) {
        while (line < wanted && at < original.size()) {
            const char c = original[at++];
            if (!is_continuation(c)) {
                ++characters;
            }
            if (c == '\n' || (c == '\r' && (at == original.size() || original[at] != '\n'))) {
                ++line;
            }
        }
        return characters;
    };
    for (const MergeEdit& edit : edits) {
        TextEdit made;
        made.begin = go_to(edit.begin);
        made.end = go_to(edit.end);
        made.text = edit.text;
        found.push_back(std::move(made));
    }
    return found;
}

std::vector<LineSpan> lines_of_spans(std::string_view original,
                                     const std::vector<CharacterSpan>& spans) {
    std::vector<LineSpan> found;
    found.reserve(spans.size());
    std::size_t line = 0;       // the line that `at` is in, or begins
    std::size_t characters = 0; // before `at`
    std::size_t at = 0;
    bool inside = false; // `at` is after the start of its line
    const auto go_to = [&](std::size_t wanted) {
        while (characters < wanted && at < original.size()) {
            const char c = original[at++];
            while (at < original.size() && is_continuation(original[at])) {
                ++at;
            }
            ++characters;
            inside = true;
            if (c == '\n' || (c == '\r' && (at == original.size() || original[at] != '\n'))) {
                ++line;
                inside = false;
            }
        }
    };
    for (const CharacterSpan& span : spans) {
        go_to(span.begin);
        const std::size_t begin = line;
        go_to(span.end);
        found.push_back(LineSpan{begin, line + (inside ? 1 : 0)});
    }
    return found;
}

GatheredEdits gather_edits(std::string_view original, std::vector<TextEdit> edits,
                           std::size_t most) {
    GatheredEdits found;
    if (edits.size() <= most || most == 0) {
        found.edits = std::move(edits);
        return found;
    }
    found.moves.reserve(edits.size());
    for (const TextEdit& edit : edits) {
        found.moves.push_back(TextMove{edit.begin, edit.end, characters_in(edit.text)});
    }
    std::size_t characters = 0;
    std::size_t at = 0;
    // Goes on to character `wanted` and gives what was passed.
    const auto pass = [&](std::size_t wanted) {
        const std::size_t from = at;
        while (characters < wanted && at < original.size()) {
            ++at;
            while (at < original.size() && is_continuation(original[at])) {
                ++at;
            }
            ++characters;
        }
        return original.substr(from, at - from);
    };
    const std::size_t each = (edits.size() + most - 1) / most; // so many edits in one
    for (std::size_t i = 0; i < edits.size(); ++i) {
        const std::string_view between = pass(edits[i].begin);
        if (i % each == 0) {
            found.edits.push_back(std::move(edits[i]));
        } else {
            TextEdit& joined = found.edits.back();
            joined.text += between;
            joined.text += edits[i].text;
            joined.end = edits[i].end;
        }
        pass(found.edits.back().end);
    }
    return found;
}

std::size_t moved_offset(const std::vector<TextMove>& moves, std::size_t offset) {
    std::size_t gone = 0;
    std::size_t come = 0;
    for (const TextMove& move : moves) {
        if (offset < move.begin) {
            break;
        }
        if (offset < move.end) { // in the text that went
            return move.begin - gone + come + move.characters;
        }
        gone += move.end - move.begin;
        come += move.characters;
    }
    return offset - gone + come;
}

} // namespace vermilion
