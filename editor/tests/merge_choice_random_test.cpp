// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A person and another program at work on one file in a random order: edits, merges, choices, some
// of them taken back, Undo, Redo and saves. Whatever they do, no line that the other program wrote
// goes from the file unless the text has had it, somebody decided against it, or the save asked.

#include <gtest/gtest.h>

#include <cstdlib>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "core/text_lines.h"
#include "merge_choice_test_util.h"

using namespace merge_test; // NOLINT: the names of the fixture

namespace {

class RandomMergeTest : public MergeChoiceTest {
protected:
    int below(int limit) { return static_cast<int>(random_() % static_cast<unsigned>(limit)); }

    static std::vector<std::string> lines_of(const std::string& text) {
        const std::vector<std::size_t> starts = vermilion::line_starts(text);
        std::vector<std::string> lines;
        for (std::size_t i = 0; i + 1 < starts.size(); ++i) {
            std::string line(vermilion::lines_of(text, starts, i, i + 1));
            if (!line.empty() && line.back() == '\n') {
                line.pop_back();
            }
            lines.push_back(line);
        }
        return lines;
    }

    // Some lines of `text` replaced, added and taken out; the new ones are `who` and a number.
    std::string edited(const std::string& text, const std::string& who) {
        std::vector<std::string> lines = lines_of(text);
        for (int i = 1 + below(2); i > 0; --i) {
            const int line_at = below(2) == 0 ? focus_ + below(2) : below(1000);
            const auto at = lines.begin() + line_at % (static_cast<int>(lines.size()) + 1);
            const std::string line = who + std::to_string(++made_);
            if (below(3) == 0 || at == lines.end()) {
                lines.insert(at, line);
            } else if (below(4) == 0) {
                lines.erase(at);
            } else {
                *at = line;
            }
        }
        std::string all;
        for (const std::string& line : lines) {
            all += line + "\n";
        }
        if (below(8) == 0 && !all.empty()) {
            all.pop_back();
        }
        return all;
    }

    // One edit of the person's: whole lines, or characters that may join two of them.
    void type_somewhere() {
        GtkTextIter begin;
        const int characters = gtk_text_buffer_get_char_count(buffer());
        gtk_text_buffer_get_iter_at_offset(buffer(), &begin, below(characters + 1));
        if (below(2) == 0) {
            const int lines = gtk_text_buffer_get_line_count(buffer());
            gtk_text_buffer_get_iter_at_line(buffer(), &begin, (focus_ + below(2)) % lines);
        }
        GtkTextIter end = begin;
        if (below(2) == 0) {
            gtk_text_iter_set_line_offset(&begin, 0);
            end = begin;
            gtk_text_iter_forward_line(&end);
        } else {
            gtk_text_iter_forward_chars(&end, below(4));
        }
        const std::string words =
            below(4) == 0 ? "" : "mine" + std::to_string(++made_) + (below(3) == 0 ? "" : "\n");
        gtk_text_buffer_begin_user_action(buffer());
        gtk_text_buffer_delete(buffer(), &begin, &end);
        gtk_text_buffer_insert(buffer(), &begin, words.c_str(), -1);
        gtk_text_buffer_end_user_action(buffer());
        see();
    }

    // What the text has now was seen by the person.
    void see() {
        for (const std::string& line : lines_of(text())) {
            handled_.insert(line);
        }
    }

    void write_theirs() {
        write_file(path_, edited(read_file(path_), "theirs"));
        external_->check(id_);
        settle();
        see(); // an unedited document is loaded again
    }

    void merge_if_offered() {
        if (page()->banner_visible() && merge_button() != nullptr) {
            const std::size_t before = page()->undecided();
            merge();
            settle();
            see();
            carried_ += before > 0 && page()->undecided() > 0 ? 1 : 0;
        }
    }

    void choose_something() {
        compare();
        const std::vector<DiffChange> changes = report_.layout.changes;
        if (changes.empty()) {
            return;
        }
        const auto index = static_cast<std::size_t>(below(static_cast<int>(changes.size())));
        const auto choice = static_cast<DiffChoice>(below(3));
        if (!vermilion::can_choose(changes[index], choice)) {
            return;
        }
        const std::string before = text();
        const std::size_t open = page()->undecided();
        const std::string left = compared_.left.side.text;
        ASSERT_TRUE(choose(index, choice)) << told();
        if (choice == DiffChoice::KeepMine) {
            ASSERT_EQ(text(), before) << told();
        }
        if (changes[index].place != kNoPlace) {
            ASSERT_LT(page()->undecided(), open) << told();
            const std::vector<std::string> theirs = lines_of(left);
            for (std::size_t i = changes[index].a_begin; i < changes[index].a_end; ++i) {
                handled_.insert(theirs[i]);
            }
        }
        see();
        const std::size_t left_open = page()->undecided();
        if (below(3) == 0) {
            ASSERT_TRUE(take_back()) << told();
            ASSERT_EQ(text(), before) << told();
            ASSERT_EQ(page()->undecided(), open) << told();
        } else if (choice == DiffChoice::UseLeft && below(2) == 0) {
            // The change is gone from the comparison, and no other one has come.
            ASSERT_LE(compare().layout.changes.size(), changes.size()) << told();
            ASSERT_EQ(page()->undecided(), left_open) << told();
        }
    }

    // Saves; with a question it is answered so that the save goes on.
    void save() {
        std::optional<bool> saved;
        saves_->save(id_, [&saved](bool ok) { saved = ok; });
        ASSERT_TRUE(pump_until(
            [&saved] { return saved.has_value() || question_button("Save Anyway") != nullptr; }));
        if (!saved.has_value()) {
            ++asked_;
            press("Save Anyway");
            // A place undecided and a file changed since are two questions.
            ASSERT_TRUE(pump_until([&saved] {
                return saved.has_value() || question_button("Save Anyway") != nullptr;
            }));
            if (!saved.has_value()) {
                press("Save Anyway");
            }
        } else {
            ++silent_;
            for (const std::string& line : lines_of(on_disk_)) {
                ASSERT_EQ(handled_.count(line), 1u) << "lost: " << line << "\n" << told();
            }
        }
        ASSERT_TRUE(pump_until([&saved] { return saved.has_value(); }));
        ASSERT_TRUE(*saved) << told();
        settle();
        ASSERT_EQ(read_file(path_), text()) << told();
        ASSERT_EQ(page()->undecided(), 0u) << told();
    }

    std::string told() const {
        std::string all = "steps " + steps_ + "\nTEXT\n" + text() + "\nDISK\n" + read_file(path_);
        return all;
    }

    std::mt19937 random_;
    std::set<std::string> handled_;
    std::string on_disk_; // the file before a save
    std::string steps_;
    int made_ = 0;
    int focus_ = 0; // both often edit here, so that their changes meet
    int asked_ = 0;
    int silent_ = 0;
    int carried_ = 0; // merges of a document that had open places before and after
};

TEST_F(RandomMergeTest, NoLineOfTheFileGoesWithoutAWord) {
    const char* wanted = std::getenv("VERMILION_MERGE_ROUNDS"); // more of them by hand
    const int rounds = wanted != nullptr ? std::atoi(wanted) : 25;
    const char* first = std::getenv("VERMILION_MERGE_SEED");
    const int seed = first != nullptr ? std::atoi(first) : 1;
    see();
    for (int round = seed; round < seed + rounds; ++round) {
        random_.seed(static_cast<unsigned>(round));
        focus_ = below(12);
        steps_ = "round " + std::to_string(round) + ": ";
        for (int step = 0; step < 24; ++step) {
            const int what = below(16);
            steps_ += static_cast<char>('a' + what);
            if (what < 4) {
                write_theirs();
                if (below(2) == 0) {
                    merge_if_offered();
                }
            } else if (what == 4) {
                merge_if_offered();
            } else if (what < 7) {
                choose_something();
            } else if (what == 7) {
                gtk_text_buffer_undo(buffer());
            } else if (what == 8) {
                gtk_text_buffer_redo(buffer());
            } else if (what < 11) {
                on_disk_ = read_file(path_);
                save();
            } else {
                type_somewhere();
            }
            settle();
            if (HasFatalFailure()) {
                return;
            }
        }
    }
    if (rounds >= 25) {
        EXPECT_GT(asked_, 0);
        EXPECT_GT(silent_, 0);
        EXPECT_GT(carried_, 0);
    }
}

} // namespace
