// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The project sequence: which step follows which answer.

#include "project/project_sequence.h"

namespace vermilion {

namespace {

// A step, an answer to it and the step that always follows. The answers whose next step depends on
// the goal are in ProjectSequence::answer().
struct Move {
    SequenceStep from;
    SequenceAnswer answer;
    SequenceStep to;
};

constexpr Move kMoves[] = {
    {SequenceStep::CheckTarget, SequenceAnswer::Good, SequenceStep::AskChanged},
    {SequenceStep::CheckTarget, SequenceAnswer::Failed, SequenceStep::Stopped},
    {SequenceStep::AskChanged, SequenceAnswer::Cancel, SequenceStep::Stopped},
    {SequenceStep::ShowFlushed, SequenceAnswer::Good, SequenceStep::SaveUser},
    {SequenceStep::ShowFlushed, SequenceAnswer::Cancel, SequenceStep::Stopped},
    {SequenceStep::SaveUser, SequenceAnswer::Failed, SequenceStep::AskSaveFailed},
    {SequenceStep::AskSaveFailed, SequenceAnswer::TryAgain, SequenceStep::SaveUser},
    {SequenceStep::AskSaveFailed, SequenceAnswer::Cancel, SequenceStep::Stopped},
    {SequenceStep::OpenTarget, SequenceAnswer::Good, SequenceStep::SettleUser},
    {SequenceStep::OpenTarget, SequenceAnswer::Ask, SequenceStep::AskLastGood},
    {SequenceStep::OpenTarget, SequenceAnswer::Failed, SequenceStep::Stopped},
    {SequenceStep::AskLastGood, SequenceAnswer::UseCopy, SequenceStep::SettleUser},
    {SequenceStep::AskLastGood, SequenceAnswer::StartFresh, SequenceStep::SettleUser},
    {SequenceStep::SettleUser, SequenceAnswer::Good, SequenceStep::BringBack},
    {SequenceStep::BringBack, SequenceAnswer::Good, SequenceStep::Done},
    {SequenceStep::Leave, SequenceAnswer::Good, SequenceStep::Done},
};

} // namespace

ProjectSequence::ProjectSequence(SequenceGoal goal, bool project_open, bool keeps)
    : goal_(goal), saves_(project_open && keeps),
      step_(goal == SequenceGoal::Open ? SequenceStep::CheckTarget : SequenceStep::AskChanged) {}

SequenceStep ProjectSequence::after_changed() const {
    if (!saves_) {
        return after_saved();
    }
    return goal_ == SequenceGoal::Restart ? SequenceStep::SaveUser : SequenceStep::ShowFlushed;
}

SequenceStep ProjectSequence::after_saved() const {
    const bool leaves = goal_ == SequenceGoal::Quit || goal_ == SequenceGoal::Restart;
    return leaves ? SequenceStep::Leave : SequenceStep::CloseTabs;
}

void ProjectSequence::answer(SequenceAnswer answer) {
    if (step_ == SequenceStep::AskLastGood && answer == SequenceAnswer::UseCopy) {
        last_good_ = LastGoodAnswer::UseCopy;
    }
    const bool good = answer == SequenceAnswer::Good;
    if (step_ == SequenceStep::AskChanged && good) {
        step_ = after_changed();
        return;
    }
    if ((step_ == SequenceStep::SaveUser && good) ||
        (step_ == SequenceStep::AskSaveFailed && answer == SequenceAnswer::CloseAnyway)) {
        step_ = after_saved();
        return;
    }
    if (step_ == SequenceStep::CloseTabs && good) {
        step_ = goal_ == SequenceGoal::Open ? SequenceStep::OpenTarget : SequenceStep::Done;
        return;
    }
    for (const Move& move : kMoves) {
        if (move.from == step_ && move.answer == answer) {
            step_ = move.to;
            return;
        }
    }
}

SequenceAnswer opened_answer(const OpenedProject& project) {
    return project.user.last_good.has_value() ? SequenceAnswer::Ask : SequenceAnswer::Good;
}

} // namespace vermilion
