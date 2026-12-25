// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the open queue: the looks that go together, the order of the files, the ones that are
// late, and the tabs that have not come back (LB-31).

#include "core/open_queue.h"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/open_arguments.h"

namespace {

using vermilion::OpenBatch;
using vermilion::OpenQueue;
using vermilion::OpenTurn;
using vermilion::PathKind;
using vermilion::PathLook;
using Strings = std::vector<std::string>;

OpenBatch batch_of(const Strings& paths, bool remember = true, bool kept = false) {
    OpenBatch batch;
    batch.paths = paths;
    batch.remember = remember;
    batch.kept = kept;
    return batch;
}

PathLook file_look() {
    PathLook look;
    look.kind = PathKind::File;
    return look;
}

class OpenQueueTest : public ::testing::Test {
protected:
    // Starts every look that may start, at `now_us`; the tickets are kept in looks_.
    void start_looks(std::int64_t now_us = 0) {
        while (std::optional<OpenQueue::Look> look = queue_.next_look(now_us)) {
            looks_.push_back(*look);
        }
    }

    void answer(const std::string& path) {
        for (const OpenQueue::Look& look : looks_) {
            if (look.path == path) {
                queue_.looked(look.ticket, file_look());
            }
        }
    }

    // The files that open now, each done at once; a late one has a "*" before it.
    Strings open_all() {
        Strings opened;
        while (std::optional<OpenTurn> turn = queue_.next()) {
            opened.push_back((turn->late ? "*" : "") + turn->path);
            queue_.finished();
        }
        return opened;
    }

    OpenQueue queue_;
    std::vector<OpenQueue::Look> looks_;
};

TEST_F(OpenQueueTest, AFreshQueueIsIdleAndEmpty) {
    EXPECT_FALSE(queue_.busy());
    EXPECT_TRUE(queue_.idle());
    EXPECT_TRUE(queue_.empty());
    EXPECT_FALSE(queue_.held_back());
    EXPECT_EQ(queue_.next_look(0), std::nullopt);
    EXPECT_EQ(queue_.next(), std::nullopt);
    EXPECT_EQ(queue_.oldest_look_us(), std::nullopt);
}

TEST_F(OpenQueueTest, EveryPathIsLookedAtTogetherAndNothingOpensBefore) {
    queue_.push(batch_of({"/a", "/b", "/c"}));
    EXPECT_FALSE(queue_.idle());
    EXPECT_EQ(queue_.next(), std::nullopt);
    start_looks();
    ASSERT_EQ(looks_.size(), 3u);
    EXPECT_EQ(looks_[0].path, "/a");
    EXPECT_EQ(looks_[2].path, "/c");
    EXPECT_EQ(queue_.next(), std::nullopt);
    EXPECT_FALSE(queue_.idle());
}

TEST_F(OpenQueueTest, TheFilesOpenInTheirOrderWhateverAnswersFirst) {
    queue_.push(batch_of({"/a", "/b", "/c"}));
    start_looks();
    answer("/c");
    EXPECT_TRUE(queue_.held_back());
    EXPECT_EQ(open_all(), Strings{});
    answer("/a");
    EXPECT_EQ(open_all(), Strings{"/a"});
    EXPECT_TRUE(queue_.held_back());
    answer("/b");
    EXPECT_FALSE(queue_.held_back());
    EXPECT_EQ(open_all(), (Strings{"/b", "/c"}));
    EXPECT_TRUE(queue_.idle());
    EXPECT_TRUE(queue_.empty());
}

TEST_F(OpenQueueTest, OneFileAtATime) {
    queue_.push(batch_of({"/a", "/b"}, false));
    start_looks();
    answer("/a");
    answer("/b");
    const std::optional<OpenTurn> first = queue_.next();
    ASSERT_TRUE(first.has_value());
    EXPECT_FALSE(first->batch->remember);
    ASSERT_TRUE(first->look.has_value());
    EXPECT_TRUE(queue_.busy());
    EXPECT_FALSE(queue_.idle());
    EXPECT_EQ(queue_.next(), std::nullopt);
    queue_.finished();
    queue_.finished(); // nothing more
    EXPECT_FALSE(queue_.busy());
    EXPECT_EQ(open_all(), Strings{"/b"});
}

TEST_F(OpenQueueTest, EachFileComesWithTheMarksOfItsBatch) {
    queue_.push(batch_of({"/a"}, false, true));
    queue_.push(batch_of({"/b"}));
    start_looks();
    answer("/a");
    answer("/b");
    const std::optional<OpenTurn> first = queue_.next();
    queue_.finished();
    const std::optional<OpenTurn> second = queue_.next();
    ASSERT_TRUE(first.has_value() && second.has_value());
    EXPECT_FALSE(first->batch->remember);
    EXPECT_TRUE(first->batch->kept);
    EXPECT_TRUE(second->batch->remember);
    EXPECT_FALSE(second->batch->kept);
}

TEST_F(OpenQueueTest, TheOthersGoPastAFileThatIsSilentWhichIsLateThen) {
    queue_.push(batch_of({"/a", "/slow", "/b", "/slower"}));
    start_looks();
    answer("/a");
    answer("/b");
    EXPECT_EQ(open_all(), Strings{"/a"});
    queue_.go_past();
    EXPECT_EQ(open_all(), Strings{"/b"});
    EXPECT_FALSE(queue_.idle()) << "/slower holds nothing back, so it is not late yet";
    answer("/slow");
    answer("/slower");
    EXPECT_EQ(open_all(), (Strings{"*/slow", "/slower"}));
}

TEST_F(OpenQueueTest, ALateFileHoldsNothingBack) {
    queue_.push(batch_of({"/slow", "/a"}));
    start_looks();
    answer("/a");
    queue_.go_past();
    EXPECT_FALSE(queue_.held_back());
    EXPECT_EQ(open_all(), Strings{"/a"});
    EXPECT_TRUE(queue_.idle());
    EXPECT_FALSE(queue_.empty());
    queue_.push(batch_of({"/b"}));
    start_looks();
    answer("/b");
    EXPECT_FALSE(queue_.held_back());
    EXPECT_EQ(open_all(), Strings{"/b"});
}

TEST_F(OpenQueueTest, AFileThatWasSilentForTooLongIsToldOnceAndIsLate) {
    queue_.push(batch_of({"/a", "/b"}));
    start_looks(1000);
    queue_.push(batch_of({"/c"}));
    start_looks(3000);
    EXPECT_EQ(queue_.oldest_look_us(), std::optional<std::int64_t>(1000));
    EXPECT_EQ(queue_.overdue(5999, 5000), Strings{});
    answer("/b");
    EXPECT_EQ(queue_.overdue(6000, 5000), Strings{"/a"});
    EXPECT_EQ(queue_.overdue(6001, 5000), Strings{});
    EXPECT_EQ(queue_.oldest_look_us(), std::optional<std::int64_t>(3000));
    EXPECT_EQ(open_all(), Strings{"/b"});
    EXPECT_EQ(queue_.overdue(8000, 5000), Strings{"/c"});
    EXPECT_EQ(queue_.oldest_look_us(), std::nullopt);
    EXPECT_TRUE(queue_.idle());
    answer("/a");
    EXPECT_FALSE(queue_.idle());
    EXPECT_EQ(open_all(), Strings{"*/a"});
}

// The status bar is still told of a file that the others went past.
TEST_F(OpenQueueTest, AFileThatIsLateAlreadyIsStillTold) {
    queue_.push(batch_of({"/slow", "/a"}));
    start_looks(0);
    answer("/a");
    queue_.go_past();
    EXPECT_EQ(queue_.oldest_look_us(), std::optional<std::int64_t>(0));
    EXPECT_EQ(queue_.overdue(5000, 5000), Strings{"/slow"});
}

TEST_F(OpenQueueTest, OnlySoManyLooksGoAtOnce) {
    Strings paths;
    for (std::size_t i = 0; i < OpenQueue::kLooksAtOnce + 2; ++i) {
        paths.push_back("/" + std::to_string(i));
    }
    queue_.push(batch_of(paths));
    start_looks(0);
    ASSERT_EQ(looks_.size(), OpenQueue::kLooksAtOnce);
    answer("/0");
    start_looks(0);
    EXPECT_EQ(looks_.size(), OpenQueue::kLooksAtOnce + 1);
    // Every look hangs. Once they are told of, they leave their places to the ones that never
    // began.
    EXPECT_EQ(queue_.overdue(5000, 5000).size(), OpenQueue::kLooksAtOnce);
    EXPECT_EQ(open_all(), Strings{"/0"});
    EXPECT_FALSE(queue_.idle());
    start_looks(5000);
    EXPECT_EQ(looks_.size(), OpenQueue::kLooksAtOnce + 2);
    EXPECT_EQ(queue_.oldest_look_us(), std::optional<std::int64_t>(5000));
}

// A file asked for after a whole list of silent ones opens at once.
TEST_F(OpenQueueTest, SilentFilesTakeNoPlaceFromTheNext) {
    Strings paths;
    for (std::size_t i = 0; i < OpenQueue::kLooksAtOnce; ++i) {
        paths.push_back("/" + std::to_string(i));
    }
    queue_.push(batch_of(paths));
    start_looks(0);
    queue_.push(batch_of({"/a"}));
    start_looks(1);
    EXPECT_EQ(looks_.size(), OpenQueue::kLooksAtOnce);
    EXPECT_EQ(queue_.overdue(5000, 5000).size(), OpenQueue::kLooksAtOnce);
    start_looks(5000);
    answer("/a");
    EXPECT_EQ(open_all(), Strings{"/a"});
}

TEST_F(OpenQueueTest, ALongListOfSilentFilesTakesOnlySoManyThreads) {
    Strings paths;
    for (std::size_t i = 0; i < OpenQueue::kMostLooks + 3; ++i) {
        paths.push_back("/" + std::to_string(i));
    }
    queue_.push(batch_of(paths));
    std::size_t told = 0;
    for (std::int64_t now = 0; now < 20 * 5000; now += 5000) {
        start_looks(now);
        told += queue_.overdue(now + 5000, 5000).size();
    }
    EXPECT_EQ(looks_.size(), OpenQueue::kMostLooks);
    EXPECT_EQ(told, paths.size()) << "the ones that never began are told of with the last";
    EXPECT_TRUE(queue_.idle());
    answer("/7");
    start_looks(200000);
    EXPECT_EQ(looks_.size(), OpenQueue::kMostLooks + 1);
}

TEST_F(OpenQueueTest, OnePathIsLookedAtOnceForAllWhoAskForIt) {
    queue_.push(batch_of({"/dead", "/a"}));
    start_looks(0);
    queue_.push(batch_of({"/dead"}));
    queue_.push(batch_of({"/dead", "/b"}));
    start_looks(1);
    ASSERT_EQ(looks_.size(), 3u) << "/dead, /a, /b";
    answer("/dead");
    answer("/a");
    answer("/b");
    EXPECT_EQ(open_all(), (Strings{"/dead", "/a", "/dead", "/dead", "/b"}));
}

TEST_F(OpenQueueTest, AFileThatHangsAfterItsLookIsSetAsideAndComesBackLate) {
    queue_.push(batch_of({"/dead", "/a"}, false, true));
    start_looks(0);
    answer("/dead");
    EXPECT_FALSE(queue_.answered_waits() && queue_.held_back());
    answer("/a");
    const std::optional<OpenTurn> turn = queue_.next();
    ASSERT_TRUE(turn.has_value());
    EXPECT_TRUE(queue_.answered_waits());
    queue_.set_aside(100);
    EXPECT_FALSE(queue_.busy());
    EXPECT_EQ(open_all(), Strings{"/a"});
    EXPECT_TRUE(queue_.idle());
    ASSERT_EQ(queue_.kept_waiting().size(), 1u);
    EXPECT_EQ(queue_.oldest_look_us(), std::optional<std::int64_t>(100));
    EXPECT_EQ(queue_.overdue(5100, 5000), Strings{"/dead"});
    queue_.looked(turn->ticket, file_look());
    EXPECT_EQ(open_all(), Strings{"*/dead"});
    queue_.set_aside(0); // nothing runs
    EXPECT_TRUE(queue_.empty());
}

TEST_F(OpenQueueTest, AFileThatNeedsALookAfterAllGetsOneAtTheFront) {
    queue_.push(batch_of({"/a", "/b"}));
    start_looks();
    EXPECT_FALSE(looks_[0].again);
    queue_.looked(looks_[0].ticket, std::nullopt);
    answer("/b");
    ASSERT_TRUE(queue_.next().has_value());
    queue_.look_again();
    EXPECT_FALSE(queue_.busy());
    EXPECT_EQ(open_all(), Strings{});
    const std::optional<OpenQueue::Look> again = queue_.next_look(9);
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(again->path, "/a");
    EXPECT_TRUE(again->again);
    queue_.looked(again->ticket, file_look());
    EXPECT_EQ(open_all(), (Strings{"/a", "/b"}));
}

TEST_F(OpenQueueTest, AFileThatIsOpenAlreadyNeedsNoLook) {
    queue_.push(batch_of({"/a"}));
    const std::optional<OpenQueue::Look> look = queue_.next_look(0);
    ASSERT_TRUE(look.has_value());
    queue_.looked(look->ticket, std::nullopt);
    const std::optional<OpenTurn> turn = queue_.next();
    ASSERT_TRUE(turn.has_value());
    EXPECT_FALSE(turn->look.has_value());
}

TEST_F(OpenQueueTest, AnUnknownOrARepeatedAnswerIsIgnored) {
    queue_.push(batch_of({"/a"}));
    start_looks();
    queue_.looked(looks_[0].ticket + 7, file_look());
    EXPECT_EQ(open_all(), Strings{});
    answer("/a");
    answer("/a");
    EXPECT_EQ(open_all(), Strings{"/a"});
    answer("/a");
    EXPECT_TRUE(queue_.empty());
}

TEST_F(OpenQueueTest, TheKeptFilesThatHaveNotComeBackAreNamed) {
    queue_.push(batch_of({"/tab1", "/tab2", "/tab3"}, false, true));
    queue_.push(batch_of({"/other"}));
    start_looks();
    answer("/tab1");
    ASSERT_TRUE(queue_.next().has_value());
    const auto names = [this] {
        Strings paths;
        for (const OpenQueue::Kept& kept : queue_.kept_waiting()) {
            EXPECT_EQ(kept.batch->paths.size(), 3u);
            paths.push_back(kept.path);
        }
        return paths;
    };
    EXPECT_EQ(names(), (Strings{"/tab1", "/tab2", "/tab3"})) << "the running one is not back yet";
    queue_.finished();
    EXPECT_EQ(names(), (Strings{"/tab2", "/tab3"}));
}

} // namespace
