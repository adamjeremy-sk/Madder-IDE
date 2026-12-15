// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the project sequence: the order of each goal, every answer at every step, what must
// hold on every path, and a whole life of two projects on the disk.

#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/hash_key.h"
#include "project/project_folder.h"
#include "project/project_list.h"
#include "project/project_open.h"
#include "project/project_places.h"
#include "project/project_sequence.h"
#include "project_test_util.h"

namespace {

using vermilion::LastGoodAnswer;
using vermilion::OpenedProject;
using vermilion::ProjectFolder;
using vermilion::ProjectSequence;
using vermilion::Status;
using A = vermilion::SequenceAnswer;
using Goal = vermilion::SequenceGoal;
using Step = vermilion::SequenceStep;
using Steps = std::vector<Step>;

const std::vector<A> kAnswers = {A::Good,        A::Failed,  A::Cancel,     A::TryAgain,
                                 A::CloseAnyway, A::UseCopy, A::StartFresh, A::Ask};

bool over(Step step) {
    return step == Step::Done || step == Step::Stopped;
}

// The steps of a sequence given `answers` in turn, then Good until it is over.
Steps steps(ProjectSequence sequence, std::vector<A> answers = {}) {
    Steps seen = {sequence.step()};
    for (std::size_t i = 0; !over(sequence.step()) && seen.size() < 30; ++i) {
        sequence.answer(i < answers.size() ? answers[i] : A::Good);
        seen.push_back(sequence.step());
    }
    return seen;
}

TEST(ProjectSequenceTest, OpeningWithNoProjectOpen) {
    EXPECT_EQ(steps({Goal::Open, false, false}),
              (Steps{Step::CheckTarget, Step::AskChanged, Step::CloseTabs, Step::OpenTarget,
                     Step::SettleUser, Step::BringBack, Step::Done}));
}

TEST(ProjectSequenceTest, SwitchingFromOneProjectToAnother) {
    EXPECT_EQ(
        steps({Goal::Open, true, true}),
        (Steps{Step::CheckTarget, Step::AskChanged, Step::ShowFlushed, Step::SaveUser,
               Step::CloseTabs, Step::OpenTarget, Step::SettleUser, Step::BringBack, Step::Done}));
}

TEST(ProjectSequenceTest, ClosingQuittingAndRestarting) {
    EXPECT_EQ(
        steps({Goal::Close, true, true}),
        (Steps{Step::AskChanged, Step::ShowFlushed, Step::SaveUser, Step::CloseTabs, Step::Done}));
    EXPECT_EQ(steps({Goal::Quit, true, true}), (Steps{Step::AskChanged, Step::ShowFlushed,
                                                      Step::SaveUser, Step::Leave, Step::Done}));
    EXPECT_EQ(steps({Goal::Restart, true, true}),
              (Steps{Step::AskChanged, Step::SaveUser, Step::Leave, Step::Done}));
    for (Goal goal : {Goal::Quit, Goal::Restart}) {
        EXPECT_EQ(steps({goal, false, true}), (Steps{Step::AskChanged, Step::Leave, Step::Done}));
    }
}

TEST(ProjectSequenceTest, AReadOnlyProjectIsNeverSaved) {
    EXPECT_EQ(steps({Goal::Close, true, false}),
              (Steps{Step::AskChanged, Step::CloseTabs, Step::Done}));
    EXPECT_EQ(steps({Goal::Quit, true, false}), (Steps{Step::AskChanged, Step::Leave, Step::Done}));
}

TEST(ProjectSequenceTest, AProjectThatCannotBeReadStopsBeforeAnyQuestion) {
    EXPECT_EQ(steps({Goal::Open, true, true}, {A::Failed}),
              (Steps{Step::CheckTarget, Step::Stopped}));
}

TEST(ProjectSequenceTest, CancelStopsWithTheProjectOpen) {
    EXPECT_EQ(steps({Goal::Close, true, true}, {A::Cancel}),
              (Steps{Step::AskChanged, Step::Stopped}));
    EXPECT_EQ(steps({Goal::Close, true, true}, {A::Good, A::Cancel}),
              (Steps{Step::AskChanged, Step::ShowFlushed, Step::Stopped}));
    EXPECT_EQ(steps({Goal::Close, true, true}, {A::Good, A::Good, A::Failed, A::Cancel}),
              (Steps{Step::AskChanged, Step::ShowFlushed, Step::SaveUser, Step::AskSaveFailed,
                     Step::Stopped}));
}

TEST(ProjectSequenceTest, ASaveThatFailsCanBeTriedAgainOrLeft) {
    EXPECT_EQ(steps({Goal::Quit, true, true},
                    {A::Good, A::Good, A::Failed, A::TryAgain, A::Failed, A::CloseAnyway}),
              (Steps{Step::AskChanged, Step::ShowFlushed, Step::SaveUser, Step::AskSaveFailed,
                     Step::SaveUser, Step::AskSaveFailed, Step::Leave, Step::Done}));
    EXPECT_EQ(steps({Goal::Restart, true, true}, {A::Good, A::Failed, A::TryAgain}),
              (Steps{Step::AskChanged, Step::SaveUser, Step::AskSaveFailed, Step::SaveUser,
                     Step::Leave, Step::Done}));
}

TEST(ProjectSequenceTest, TheLastGoodCopyIsAskedAbout) {
    for (const auto& [answer, expected] : {std::pair(A::UseCopy, LastGoodAnswer::UseCopy),
                                           std::pair(A::StartFresh, LastGoodAnswer::StartFresh)}) {
        ProjectSequence sequence(Goal::Open, false, false);
        for (A given : {A::Good, A::Good, A::Good}) {
            sequence.answer(given);
        }
        ASSERT_EQ(sequence.step(), Step::OpenTarget);
        EXPECT_EQ(sequence.last_good(), LastGoodAnswer::StartFresh);
        sequence.answer(A::Ask);
        ASSERT_EQ(sequence.step(), Step::AskLastGood);
        sequence.answer(answer);
        EXPECT_EQ(sequence.step(), Step::SettleUser);
        EXPECT_EQ(sequence.last_good(), expected);
    }
}

// The answers that move each step on; every other one changes nothing.
TEST(ProjectSequenceTest, AnAnswerAStepDoesNotTakeChangesNothing) {
    const std::vector<std::pair<Step, std::vector<A>>> taken = {
        {Step::CheckTarget, {A::Good, A::Failed}},
        {Step::AskChanged, {A::Good, A::Cancel}},
        {Step::ShowFlushed, {A::Good, A::Cancel}},
        {Step::SaveUser, {A::Good, A::Failed}},
        {Step::AskSaveFailed, {A::TryAgain, A::CloseAnyway, A::Cancel}},
        {Step::CloseTabs, {A::Good}},
        {Step::OpenTarget, {A::Good, A::Ask, A::Failed}},
        {Step::AskLastGood, {A::UseCopy, A::StartFresh}},
        {Step::SettleUser, {A::Good}},
        {Step::BringBack, {A::Good}},
    };
    // One way through that meets every step but Leave.
    ProjectSequence sequence(Goal::Open, true, true);
    for (const A next : {A::Good, A::Good, A::Good, A::Failed, A::CloseAnyway, A::Good, A::Ask,
                         A::UseCopy, A::Good, A::Good}) {
        const auto row = std::find_if(taken.begin(), taken.end(), [&sequence](const auto& entry) {
            return entry.first == sequence.step();
        });
        ASSERT_NE(row, taken.end());
        for (A answer : kAnswers) {
            ProjectSequence tried = sequence;
            tried.answer(answer);
            const bool moves =
                std::find(row->second.begin(), row->second.end(), answer) != row->second.end();
            EXPECT_EQ(tried.step() != sequence.step(), moves)
                << static_cast<int>(row->first) << " " << static_cast<int>(answer);
        }
        sequence.answer(next);
    }
    for (A answer : kAnswers) {
        sequence.answer(answer);
        EXPECT_EQ(sequence.step(), Step::Done);
    }
}

// Follows every answer at every step, up to one failed save tried again, and checks each path.
class EveryPath {
public:
    EveryPath(Goal goal, bool project_open, bool keeps)
        : goal_(goal), saves_(project_open && keeps) {
        follow(ProjectSequence(goal, project_open, keeps), {});
    }

    int paths = 0;

private:
    void follow(const ProjectSequence& sequence, Steps before) {
        before.push_back(sequence.step());
        if (over(sequence.step())) {
            ++paths;
            check(before);
            return;
        }
        for (A answer : kAnswers) {
            ProjectSequence next = sequence;
            next.answer(answer);
            if (next.step() != sequence.step() && count(before, Step::SaveUser) < 3) {
                follow(next, before);
            }
        }
    }

    static long count(const Steps& steps, Step step) {
        return std::count(steps.begin(), steps.end(), step);
    }

    void check(const Steps& path) const {
        const auto place = [&path](Step step) {
            return std::find(path.begin(), path.end(), step) - path.begin();
        };
        const auto has = [&path](Step step) { return count(path, step) > 0; };
        EXPECT_EQ(has(Step::SaveUser) && !saves_, false);
        EXPECT_EQ(has(Step::ShowFlushed) && (!saves_ || goal_ == Goal::Restart), false);
        for (Step last : {Step::CloseTabs, Step::Leave}) {
            if (has(last)) {
                EXPECT_LT(place(Step::AskChanged), place(last));
                EXPECT_EQ(has(Step::SaveUser), saves_);
                EXPECT_LE(place(Step::SaveUser), place(last) + (saves_ ? 0 : path.size()));
            }
        }
        if (has(Step::OpenTarget)) {
            EXPECT_EQ(goal_, Goal::Open);
            EXPECT_LT(place(Step::CheckTarget), place(Step::AskChanged));
            EXPECT_EQ(place(Step::CloseTabs) + 1, place(Step::OpenTarget));
        }
        const bool leaves = goal_ == Goal::Quit || goal_ == Goal::Restart;
        if (path.back() == Step::Done) {
            EXPECT_EQ(has(Step::Leave), leaves);
            EXPECT_EQ(has(Step::BringBack), goal_ == Goal::Open);
        }
    }

    Goal goal_;
    bool saves_;
};

TEST(ProjectSequenceTest, EveryPathKeepsTheOrder) {
    for (Goal goal : {Goal::Open, Goal::Close, Goal::Quit, Goal::Restart}) {
        for (bool project_open : {false, true}) {
            for (bool keeps : {false, true}) {
                EXPECT_GE(EveryPath(goal, project_open, keeps).paths, 2);
            }
        }
    }
    EXPECT_GT(EveryPath(Goal::Open, true, true).paths, 20);
}

// Carries the steps out on the disk as the window will, with the answers a person gives.
class ProjectLife : public project_test::FolderTest {
protected:
    void make_project(const std::string& name) const {
        make_file(name + "/a.cpp", "x");
        make_file(name + "/src/b.cpp", "x");
        ASSERT_TRUE(vermilion::create_project(at(name), name).is_ok());
    }

    // Runs `goal`, opening the project `target`; `copy` is the answer about the last good copy.
    Step run(Goal goal, const std::string& target = "", A copy = A::UseCopy) {
        ProjectSequence sequence(goal, !open_.path.empty(), open_.keeps);
        while (!over(sequence.step())) {
            sequence.answer(carry_out(sequence, at(target), copy));
        }
        return sequence.step();
    }

    A carry_out(const ProjectSequence& sequence, const std::string& target, A copy) {
        switch (sequence.step()) {
        case Step::CheckTarget:
            return vermilion::check_project(target).is_ok() ? A::Good : A::Failed;
        case Step::SaveUser: {
            const Status saved = vermilion::save_user(
                std::move(ProjectFolder::open(open_.path)).value(),
                vermilion::remember_places(open_.path, tabs_, folders_, open_.token));
            return saved.is_ok() ? A::Good : A::Failed;
        }
        case Step::AskSaveFailed:
            return A::CloseAnyway;
        case Step::CloseTabs:
            open_ = OpenedProject{};
            tabs_ = {};
            folders_ = {};
            return A::Good;
        case Step::OpenTarget: {
            auto opened = vermilion::open_project(target, list_, vermilion::system_key_sources());
            if (!opened.is_ok()) {
                return A::Failed;
            }
            open_ = std::move(opened).value();
            return vermilion::opened_answer(open_);
        }
        case Step::AskLastGood:
            return copy;
        case Step::SettleUser: {
            const auto settled =
                vermilion::settle_user(std::move(ProjectFolder::open(open_.path)).value(),
                                       open_.user, sequence.last_good(), open_.token);
            EXPECT_EQ(settled.problem, "");
            tabs_ = vermilion::remembered_tabs(open_.path, settled.file);
            folders_ = vermilion::remembered_folders(open_.path, settled.file);
            return A::Good;
        }
        default:
            return A::Good;
        }
    }

    vermilion::ProjectList list_;
    OpenedProject open_;
    vermilion::LastTabs tabs_;
    std::vector<std::string> folders_;
};

TEST_F(ProjectLife, TwoProjectsKeepTheirTabsApart) {
    make_project("p");
    make_project("q");
    make_file("notes.txt", "x");
    ASSERT_EQ(run(Goal::Open, "p"), Step::Done);
    tabs_ = {{at("p/a.cpp"), at("notes.txt"), at("p/src/b.cpp")}, 2};
    folders_ = {at("p/src")};
    ASSERT_EQ(run(Goal::Open, "q"), Step::Done);
    EXPECT_TRUE(tabs_.paths.empty());
    tabs_ = {{at("q/a.cpp")}, 0};
    ASSERT_EQ(run(Goal::Open, "p"), Step::Done);
    EXPECT_EQ(tabs_, (vermilion::LastTabs{{at("p/a.cpp"), at("p/src/b.cpp")}, 1}));
    EXPECT_EQ(folders_, std::vector<std::string>{at("p/src")});
    EXPECT_EQ(run(Goal::Open, "gone"), Step::Stopped);
    EXPECT_EQ(open_.path, at("p"));
    EXPECT_EQ(run(Goal::Close), Step::Done);
    EXPECT_EQ(open_.path, "");
}

TEST_F(ProjectLife, ADamagedFileGivesTheLastGoodTabs) {
    make_project("p");
    ASSERT_EQ(run(Goal::Open, "p"), Step::Done);
    tabs_ = {{at("p/a.cpp")}, 0};
    ASSERT_EQ(run(Goal::Close), Step::Done);
    make_file("p/.vermilion/user.vpf", "damaged");
    ASSERT_EQ(run(Goal::Open, "p", A::UseCopy), Step::Done);
    EXPECT_EQ(tabs_.paths, std::vector<std::string>{at("p/a.cpp")});
    EXPECT_EQ(text_of("p/.vermilion/user.vpf.bad"), "damaged");

    ASSERT_EQ(run(Goal::Close), Step::Done);
    make_file("p/.vermilion/user.vpf", "damaged again");
    ASSERT_EQ(run(Goal::Open, "p", A::StartFresh), Step::Done);
    EXPECT_TRUE(tabs_.paths.empty());
}

} // namespace
