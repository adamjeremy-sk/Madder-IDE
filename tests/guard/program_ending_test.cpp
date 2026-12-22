// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of end_programs() and end_by_pidfd(), on the test's own children only: the polite end by
// SIGTERM, the stubborn by SIGKILL after the grace, a stopped one quits by itself, and a pid that
// no longer names the process found is never signalled.

#include "apps/vermilion-guard/program_ending.h"

#include <gtest/gtest.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <climits>
#include <csignal>

#include "test_children.h"

namespace {

using guard_test::ChildPlan;
using guard_test::Hold;
using guard_test::user_for;
using vermilion::end_programs;
using vermilion::EndReport;

using Clock = std::chrono::steady_clock;

long long ms_since(Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
}

// The pids of `names`, in their order.
std::vector<pid_t> pids_of(const std::vector<vermilion::ProgramName>& names) {
    std::vector<pid_t> pids;
    for (const vermilion::ProgramName& name : names) {
        pids.push_back(name.pid);
    }
    return pids;
}

class ProgramEndingTest : public guard_test::ChildrenTest {};

TEST_F(ProgramEndingTest, EndsThePoliteBySigtermAndTheStubbornBySigkill) {
    make_file("open", "text");
    make_file("mapped", "bytes");
    ChildPlan stubborn{Hold::File, at("open"), "stubborn"};
    stubborn.term_ignored = true;
    const pid_t pids[] = {children_.start({Hold::Folder, root_}),
                          children_.start({Hold::File, at("open")}),
                          children_.start({Hold::Map, at("mapped")}), children_.start(stubborn)};
    for (const pid_t pid : pids) {
        ASSERT_GT(pid, 0);
    }
    const auto found = vermilion::find_drive_users(device_, ::getuid());
    ASSERT_TRUE(found) << found.error().message;
    // Never the others found: only this test's children are ended.
    const std::vector<vermilion::DriveUser> mine =
        guard_test::only_these(found.value().users, children_.pids());
    ASSERT_EQ(mine.size(), 4u);
    const Clock::time_point start = Clock::now();
    const EndReport report = end_programs(mine, 300);
    EXPECT_GE(ms_since(start), 300);
    ASSERT_EQ(report.ended.size(), 4u);
    for (std::size_t i = 0; i < mine.size(); ++i) {
        EXPECT_EQ(report.ended[i].pid, mine[i].pid);
        EXPECT_EQ(report.ended[i].comm, mine[i].comm);
    }
    EXPECT_TRUE(report.not_ended.empty());
    for (const pid_t pid : pids) {
        const int status = children_.wait_for(pid);
        ASSERT_TRUE(WIFSIGNALED(status)) << pid;
        EXPECT_EQ(WTERMSIG(status), pid == pids[3] ? SIGKILL : SIGTERM) << pid;
    }
}

TEST_F(ProgramEndingTest, ReturnsAsSoonAsAllHaveGone) {
    const pid_t first = children_.start({Hold::Folder, root_});
    const pid_t second = children_.start({Hold::Folder, root_});
    ASSERT_GT(first, 0);
    ASSERT_GT(second, 0);
    const Clock::time_point start = Clock::now();
    const EndReport report = end_programs(
        {user_for(first, vermilion::kHoldFolder), user_for(second, vermilion::kHoldFolder)}, 20000);
    EXPECT_LT(ms_since(start), 5000);
    EXPECT_EQ(pids_of(report.ended), (std::vector<pid_t>{first, second}));
    EXPECT_EQ(WTERMSIG(children_.wait_for(first)), SIGTERM);
    EXPECT_EQ(WTERMSIG(children_.wait_for(second)), SIGTERM);
}

TEST_F(ProgramEndingTest, AStoppedProgramGetsToQuitByItself) {
    ChildPlan plan{Hold::Folder, root_};
    plan.term_handled = true;
    const pid_t child = children_.start(plan);
    ASSERT_GT(child, 0);
    children_.stop(child);
    const EndReport report = end_programs({user_for(child, vermilion::kHoldFolder)}, 5000);
    EXPECT_EQ(pids_of(report.ended), std::vector<pid_t>{child});
    const int status = children_.wait_for(child);
    ASSERT_TRUE(WIFEXITED(status));
    EXPECT_EQ(WEXITSTATUS(status), 7); // its SIGTERM handler ran: SIGCONT let it
}

TEST_F(ProgramEndingTest, EndsTheProcessOfAPidfdPolitelyOrByForce) {
    ChildPlan stubborn{Hold::Folder, root_};
    stubborn.term_ignored = true;
    const pid_t polite = children_.start({Hold::Folder, root_});
    const pid_t hard = children_.start(stubborn);
    ASSERT_GT(polite, 0);
    ASSERT_GT(hard, 0);
    const int polite_fd = static_cast<int>(::syscall(SYS_pidfd_open, polite, 0));
    const int hard_fd = static_cast<int>(::syscall(SYS_pidfd_open, hard, 0));
    ASSERT_GE(polite_fd, 0);
    ASSERT_GE(hard_fd, 0);
    Clock::time_point start = Clock::now();
    EXPECT_TRUE(vermilion::end_by_pidfd(polite_fd, 5000));
    EXPECT_LT(ms_since(start), 4000);
    EXPECT_EQ(WTERMSIG(children_.wait_for(polite)), SIGTERM);
    EXPECT_TRUE(vermilion::end_by_pidfd(polite_fd, 5000)); // it had ended already
    start = Clock::now();
    EXPECT_TRUE(vermilion::end_by_pidfd(hard_fd, 200));
    EXPECT_GE(ms_since(start), 200);
    EXPECT_EQ(WTERMSIG(children_.wait_for(hard)), SIGKILL);
    ::close(polite_fd);
    ::close(hard_fd);
}

TEST_F(ProgramEndingTest, NeverSignalsAPidWhoseStartTimeDiffers) {
    const pid_t child = children_.start({Hold::Folder, root_});
    ASSERT_GT(child, 0);
    vermilion::DriveUser stale = user_for(child, vermilion::kHoldFolder);
    stale.start_time += 1; // the process found was another that had this pid
    const EndReport report = end_programs({stale}, 100);
    EXPECT_EQ(pids_of(report.ended), std::vector<pid_t>{child});
    EXPECT_TRUE(children_.running(child));
}

TEST_F(ProgramEndingTest, AProgramThatHasEndedHasEnded) {
    const pid_t child = children_.start({Hold::Folder, root_});
    ASSERT_GT(child, 0);
    const vermilion::DriveUser gone = user_for(child, vermilion::kHoldFolder);
    // Ended but not waited for: its pid is still its own, and a signal to it does nothing.
    children_.kill_unwaited(child);
    const Clock::time_point start = Clock::now();
    const EndReport report = end_programs({gone}, 5000);
    EXPECT_LT(ms_since(start), 1000);
    EXPECT_EQ(pids_of(report.ended), std::vector<pid_t>{child});
    EXPECT_TRUE(report.not_ended.empty());
}

TEST_F(ProgramEndingTest, APidWithNoProcessHasEnded) {
    // No process can have the pid INT_MAX: the kernel's pids stay below 4194304.
    const EndReport report = end_programs({{INT_MAX, "gone", 1, vermilion::kHoldFolder}}, 100);
    EXPECT_EQ(pids_of(report.ended), std::vector<pid_t>{INT_MAX});
    EXPECT_TRUE(report.not_ended.empty());
}

} // namespace
