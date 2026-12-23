// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A child process that installs the IDE's crash handler on a pipe and crashes, for the tests of
// the crash pipe and of the names of its frames: what it wrote and how it ended.

#pragma once

#include <string>
#include <vector>

#include "project/crash_record.h"

namespace project_test {

// How the child crashes: a write through a null pointer (SIGSEGV), or abort() (SIGABRT), each in a
// function of its own, crash_by_null_write() and crash_by_abort(), so its frames can be named; a
// null write with its frame pointer made garbage first, which the unwinder trips on (x86-64
// only); or two threads at once, one raising SIGILL and the other SIGFPE.
enum class CrashHow { NullWrite, Abort, BadFramePointer, TwoThreads };

// What the child does before it crashes.
struct CrashPlan {
    CrashPlan(CrashHow way = CrashHow::NullWrite, bool twice = false, bool gone = false)
        : how(way), install_twice(twice), reader_gone(gone) {}

    CrashHow how = CrashHow::NullWrite;
    bool install_twice = false; // installs the handler on a first pipe, then on the second
    bool reader_gone = false;   // the test closes the read ends before the child crashes
    bool uninstall = false;     // uninstalls the handler again before it crashes
    bool pipe_full = false; // the test fills the second pipe first and reads once the child ended
    // When not empty: the child lets its pipes go once the handler is installed, then makes this
    // file under the second write end's old number and writes "text\n" in it before it crashes.
    std::string file_after;
};

// What became of the child.
struct CrashedChild {
    std::string first;  // what arrived on the first pipe (install_twice)
    std::string second; // what arrived on the second pipe, where the handler last wrote
    bool ended = false; // it ended within 10 seconds (else the test killed it)
    int status = 0;     // waitpid()'s status
};

// Forks a child that turns dumping off (so no core file is written), installs the crash handler
// as `plan` says and crashes; reads what arrives on the pipes until the child has gone, and waits
// for it. The child keeps the test's address layout, so its return addresses can be placed in
// the test's own memory maps. Only that child is ever signalled.
CrashedChild crash_child(const CrashPlan& plan);

// The records in `bytes`, one per record's size, each as parse_crash_record() reads it; a last
// part shorter than a record is left out.
std::vector<vermilion::Result<vermilion::CrashRecord>> records_of(const std::string& bytes);

} // namespace project_test
