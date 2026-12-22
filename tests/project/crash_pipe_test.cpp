// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the crash pipe and the crash handler, which runs only in forked children: one record
// written as a crash ends the child, by the signal that crashed it.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <string>
#include <utility>

#include "crash_child.h"
#include "project/crash_pipe.h"
#include "project/crash_record.h"
#include "project_test_util.h"

namespace {

using project_test::CrashedChild;
using project_test::CrashHow;
using project_test::CrashPlan;

bool closes_on_exec(int fd) {
    const int flags = ::fcntl(fd, F_GETFD);
    return flags >= 0 && (flags & FD_CLOEXEC) != 0;
}

bool is_open(int fd) {
    return ::fcntl(fd, F_GETFD) >= 0;
}

// Checks that the child ended by `signal`, without a core dump, after writing two records of it:
// the first with no frames, before the stack was unwound, then the whole one.
void expect_crash_record(const CrashedChild& child, int signal) {
    ASSERT_TRUE(child.ended);
    ASSERT_TRUE(WIFSIGNALED(child.status)) << "status " << child.status;
    EXPECT_EQ(WTERMSIG(child.status), signal);
    EXPECT_FALSE(WCOREDUMP(child.status));
    EXPECT_EQ(child.second.size(), 2 * sizeof(vermilion::CrashRecord));
    const auto records = project_test::records_of(child.second);
    ASSERT_EQ(records.size(), 2u);
    for (const auto& record : records) {
        ASSERT_TRUE(record) << record.error().message;
        EXPECT_EQ(record.value().signal, signal);
    }
    EXPECT_EQ(records[0].value().frame_count, 0u);
    EXPECT_GE(records[1].value().frame_count, 1u);
    EXPECT_LE(records[1].value().frame_count, vermilion::kCrashFrames);
}

// The last record of `child`, which must be whole.
vermilion::CrashRecord last_record(const CrashedChild& child) {
    const auto records = project_test::records_of(child.second);
    EXPECT_FALSE(records.empty());
    EXPECT_TRUE(!records.empty() && records.back());
    return !records.empty() && records.back() ? records.back().value() : vermilion::CrashRecord{};
}

TEST(CrashPipe, BothEndsCloseOnExecAndCarryBytes) {
    auto made = vermilion::make_crash_pipe();
    ASSERT_TRUE(made) << made.error().message;
    vermilion::CrashPipe pipe = std::move(made.value());
    EXPECT_TRUE(closes_on_exec(pipe.read_fd()));
    EXPECT_TRUE(closes_on_exec(pipe.write_fd()));
    ASSERT_EQ(::write(pipe.write_fd(), "abc", 3), 3);
    char got[3] = {};
    ASSERT_EQ(::read(pipe.read_fd(), got, 3), 3);
    EXPECT_EQ(std::string(got, 3), "abc");
}

TEST(CrashPipe, ClosesItsEndsWhenItGoesOrIsMovedOnto) {
    auto made = vermilion::make_crash_pipe();
    ASSERT_TRUE(made);
    const int read_fd = made.value().read_fd();
    const int write_fd = made.value().write_fd();
    vermilion::CrashPipe moved = std::move(made.value());
    EXPECT_EQ(made.value().read_fd(), -1);
    EXPECT_EQ(made.value().write_fd(), -1);
    moved.close_read();
    EXPECT_EQ(moved.read_fd(), -1);
    EXPECT_FALSE(is_open(read_fd));
    EXPECT_TRUE(is_open(write_fd));
    moved = vermilion::CrashPipe(-1, -1);
    EXPECT_FALSE(is_open(write_fd));
}

TEST(CrashHandler, WritesOneRecordAndEndsByTheSegmentationFault) {
    const CrashedChild child = project_test::crash_child(CrashPlan{CrashHow::NullWrite});
    expect_crash_record(child, SIGSEGV);
    const vermilion::CrashRecord record = last_record(child);
    EXPECT_EQ(record.code, SEGV_MAPERR);
    EXPECT_EQ(record.fault_address, 0u);
}

TEST(CrashHandler, WritesOneRecordAndEndsByAbort) {
    const CrashedChild child = project_test::crash_child(CrashPlan{CrashHow::Abort});
    expect_crash_record(child, SIGABRT);
    const vermilion::CrashRecord record = last_record(child);
    EXPECT_LE(record.code, 0); // sent by a call (SI_TKILL), not by the kernel
    EXPECT_EQ(record.fault_address, 0u);
}

TEST(CrashHandler, ARecordArrivesEvenWhenTheStackCannotBeUnwound) {
#if !defined(__x86_64__)
    GTEST_SKIP() << "the frame pointer is made garbage on x86-64 only";
#endif
    const CrashedChild child = project_test::crash_child(CrashPlan{CrashHow::BadFramePointer});
    ASSERT_TRUE(child.ended);
    ASSERT_TRUE(WIFSIGNALED(child.status));
    EXPECT_EQ(WTERMSIG(child.status), SIGSEGV);
    const auto records = project_test::records_of(child.second);
    ASSERT_FALSE(records.empty()) << "nothing arrived";
    ASSERT_TRUE(records[0]) << records[0].error().message;
    EXPECT_EQ(records[0].value().signal, SIGSEGV);
    EXPECT_EQ(records[0].value().frame_count, 0u);
}

TEST(CrashHandler, OfTwoThreadsCrashingAtOnceOnlyOneWrites) {
    // Without the flag, both handlers filled the one static record: records of both signals came
    // now and then (about 1 child in 100), torn ones possible. With it, every child's records are
    // of the signal that ended it.
    for (int round = 0; round < 20; ++round) {
        SCOPED_TRACE(round);
        const CrashedChild child = project_test::crash_child(CrashPlan{CrashHow::TwoThreads});
        ASSERT_TRUE(child.ended);
        ASSERT_TRUE(WIFSIGNALED(child.status));
        const int signal = WTERMSIG(child.status);
        EXPECT_TRUE(signal == SIGILL || signal == SIGFPE) << signal;
        const auto records = project_test::records_of(child.second);
        EXPECT_EQ(records.size(), 2u);
        for (const auto& record : records) {
            ASSERT_TRUE(record) << record.error().message;
            EXPECT_EQ(record.value().signal, signal);
        }
    }
}

TEST(CrashHandler, InstallingAgainReplacesTheFd) {
    const CrashedChild child =
        project_test::crash_child(CrashPlan{CrashHow::NullWrite, /*install_twice=*/true});
    expect_crash_record(child, SIGSEGV);
    EXPECT_EQ(child.first, "");
}

class CrashHandlerFile : public project_test::FolderTest {};

TEST_F(CrashHandlerFile, KeepsItsOwnCopySoAFileThatTakesTheOldNumberIsNeverWritten) {
    CrashPlan plan{CrashHow::NullWrite};
    plan.file_after = at("project-file.txt");
    const CrashedChild child = project_test::crash_child(plan);
    expect_crash_record(child, SIGSEGV); // through the handler's own copy of the write end
    EXPECT_EQ(text_of("project-file.txt"), "text\n");
}

TEST(CrashHandler, UninstalledItWritesNothingAndTheCrashEndsTheProcess) {
    CrashPlan plan{CrashHow::NullWrite};
    plan.uninstall = true;
    const CrashedChild child = project_test::crash_child(plan);
    ASSERT_TRUE(child.ended);
    ASSERT_TRUE(WIFSIGNALED(child.status));
    EXPECT_EQ(WTERMSIG(child.status), SIGSEGV);
    EXPECT_EQ(child.second, "");
}

TEST(CrashHandler, AFullPipeNeverHoldsUpTheCrash) {
    CrashPlan plan{CrashHow::NullWrite};
    plan.pipe_full = true;
    const CrashedChild child = project_test::crash_child(plan);
    ASSERT_TRUE(child.ended) << "the handler waited on the full pipe";
    ASSERT_TRUE(WIFSIGNALED(child.status));
    EXPECT_EQ(WTERMSIG(child.status), SIGSEGV);
    EXPECT_EQ(child.second.find(std::string(vermilion::kCrashMagic, 7)), std::string::npos);
}

TEST(CrashHandler, AGuardThatHasGoneDoesNotChangeHowTheProcessEnds) {
    // With no reader, the write fails with EPIPE; the SIGPIPE it raises waits behind the crash.
    for (const CrashHow how : {CrashHow::NullWrite, CrashHow::Abort}) {
        const CrashedChild child = project_test::crash_child(
            CrashPlan{how, /*install_twice=*/false, /*reader_gone=*/true});
        ASSERT_TRUE(child.ended);
        ASSERT_TRUE(WIFSIGNALED(child.status));
        EXPECT_EQ(WTERMSIG(child.status), how == CrashHow::NullWrite ? SIGSEGV : SIGABRT);
    }
}

} // namespace
