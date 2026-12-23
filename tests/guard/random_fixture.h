// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One random run of the guard's service: two projects, the test's own IDE and a child process as a
// second one, what the test does to them, what it knows of them meanwhile, and what must hold all
// along (guard_service_random_test.cpp).

#pragma once

#include <glib.h>

#include <array>
#include <atomic>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "child_ide.h"
#include "service_fixture.h"
#include "test_loop.h"

namespace guard_test {

class RandomTest : public ServiceTest {
protected:
    void SetUp() override;
    void TearDown() override;

    bool play(unsigned seed); // one run; whether all held

private:
    enum class Who { Nobody, Mine, Child };

    // A project as the test knows it.
    struct Project {
        vermilion::GuardContainer container;
        int fd = -1;
        dev_t number = 0;      // of its cleartext device, which the fake never gives twice
        Who who = Who::Nobody; // the IDE that opened it and told the guard
        bool taken = false;    // and the guard took it
        bool asked = false;    // and asked for a lock since
        bool locking = false;  // a lock of the guard runs
        bool failed = false;   // and udisks refused it: it waits for its next start
        bool owed = false;     // it was unlocked when the computer was told to prepare
    };

    int pick(int most) { return std::uniform_int_distribution<int>(0, most)(random_); }
    bool chance(int percent) { return pick(99) < percent; }

    // The run: random_fixture.cpp has its frame, guard_service_random_test.cpp what happens in it.
    void set_up_run();
    void act();                   // one thing that happens
    void one_more(Project& each); // to the project, or to the IDE that has it
    void the_world();             // to udisks, the computer, the guard, the programs
    void an_order(Project& each); // several things in an order that matters
    void end_run();
    void clean_up();
    void pass(int ms); // time, with what must always hold looked at all along
    bool wait(const std::function<bool()>& done, int ms); // the same until `done`

    void did(const std::string& what) { trace_ += "  " + what + "\n"; }
    void violation(const std::string& what);
    void hear(const std::string& line); // a line of the guard's log
    void look();

    bool mine() const { return client_ && client_->registered() && !left_; }
    bool is_unlocked(const Project& each) const;
    bool is_mounted(const Project& each) const;
    bool is_watched(const Project& each) const;
    void lock_by_hand(Project& each); // as an IDE or another program does; udisks may refuse
    bool open_by_hand(Project& each); // unlocked and mounted; whether it is
    void register_mine();
    void leave();                  // the test's IDE unregisters
    void tell_open(Project& each); // the test's IDE says it opened it
    void sync();                   // all the test's IDE has sent has reached the guard
    void answers_again();          // late, or for the next time
    void prepare_sleep();
    void wake();
    void serve_session();
    void start_guard();

    std::mt19937 random_;
    std::string trace_;
    std::string wrong_;
    std::array<Project, 2> projects_;
    std::unique_ptr<ChildIde> child_; // an IDE that never answers LockNow
    std::string mine_id_;             // the test's IDE's registration, by the guard's log
    Who asked_ide_ = Who::Nobody;     // its LockNow is out: it counts for all it opens meanwhile
    std::vector<std::string> sessions_;
    // Shared with the workers, which may outlive the run.
    struct Shared {
        std::atomic<bool> hangs{false};    // a look at one of the programs does not return
        std::atomic<bool> may_end{false};  // the test's IDE did not answer, or left
        std::atomic<bool> slow{false};     // programs take a while to end
        std::atomic<int> endings{0};       // begun
        std::atomic<int> wrongly_ended{0}; // the test's IDE, that had answered
    };
    std::shared_ptr<Shared> shared_;
    int endings_when_given_up_ = -1; // of the only lock, given up to an IDE; -1: none
    bool idles_ = false;             // the lock time passes in this run; else no idle lock may come
    bool prompt_ = false;            // the IDE answers: sleep has the time for all
    bool away_ = false;              // udisks
    bool slept_ = false;             // the computer prepared to sleep in this run
    bool sleeping_ = false;          // now
    bool held_ = false;              // the guard still holds the delay lock then
    bool logged_out_ = false;
    bool left_ = false; // the test's IDE unregistered
};

} // namespace guard_test
