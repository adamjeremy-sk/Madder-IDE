// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The order in which a project is opened, switched, closed, or left by a quit or a restart: one
// step at a time, each carried out by the window, which then says how it went.

#pragma once

#include "project/project_open.h"
#include "project/user_store.h"

namespace vermilion {

// What the person asked for.
enum class SequenceGoal {
    Open,    // open a project: a switch when one is open, else the open files are closed for it
    Close,   // close the open project, which leaves the empty window
    Quit,    // end the program
    Restart, // end it and start it again with the same project
};

// What the window does next. Each step takes the answers named beside it.
enum class SequenceStep {
    CheckTarget,   // check_project() of the project to open: Good, or Failed (the error is shown)
    AskChanged,    // ask about each changed file: Good, or Cancel
    ShowFlushed,   // show what was flushed (until that list exists: Good): Good, or Cancel
    SaveUser,      // save_user() with the tabs and folders as they are now: Good, or Failed
    AskSaveFailed, // say why it failed and ask: TryAgain, CloseAnyway or Cancel
    CloseTabs,     // close every tab; no project is open any more: Good
    OpenTarget,    // open_project(): opened_answer(), or Failed (the error is shown)
    AskLastGood,   // ask whether to use the last good copy: UseCopy or StartFresh
    SettleUser,    // settle_user() with last_good(): Good
    BringBack,     // open the folders, and the tabs when the Project tabs setting says so: Good
    Leave,         // quit, or restart: Good
    Done,          // the goal is reached
    Stopped,       // cancelled, or a project that did not open; the rest stays as it is now
};

enum class SequenceAnswer { Good, Failed, Cancel, TryAgain, CloseAnyway, UseCopy, StartFresh, Ask };

// The sequence of one request. It begins at step(); after each answer() step() is the next one,
// until Done or Stopped. Nothing of the open project is touched before the one to open has been
// checked and the person has answered about every changed file, and its tabs close only once they
// are saved or the person has said to close anyway. A restart skips the flushed items, which stay.
// Pure logic: it reads and writes nothing.
class ProjectSequence {
public:
    // `project_open`: a project is open now. `keeps`: its tabs and folders can be kept
    // (OpenedProject::keeps; ignored when none is open): without it nothing can have been flushed
    // and nothing is saved.
    ProjectSequence(SequenceGoal goal, bool project_open, bool keeps);

    SequenceStep step() const { return step_; }

    // Moves on from step(). An answer that step() does not take changes nothing.
    void answer(SequenceAnswer answer);

    // What the person answered at AskLastGood; StartFresh when nothing was asked.
    LastGoodAnswer last_good() const { return last_good_; }

private:
    SequenceStep after_changed() const;
    SequenceStep after_saved() const;

    SequenceGoal goal_;
    bool saves_; // a project is open and can be saved
    SequenceStep step_;
    LastGoodAnswer last_good_ = LastGoodAnswer::StartFresh;
};

// The answer to OpenTarget for a project that opened: Ask when there is a last good copy to offer,
// else Good.
SequenceAnswer opened_answer(const OpenedProject& project);

} // namespace vermilion
