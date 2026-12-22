// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The IDE's side of its crash notes: the pipe to the guard, and the signal handler that writes a
// CrashRecord down it when the IDE crashes.

#pragma once

#include "core/result.h"

namespace vermilion {

// The two ends of a crash pipe, each closed when the object goes or when another is moved onto
// it. The object is not copyable.
class CrashPipe {
public:
    CrashPipe(int read_fd, int write_fd) : read_fd_(read_fd), write_fd_(write_fd) {}
    ~CrashPipe();
    CrashPipe(CrashPipe&& other) noexcept;
    CrashPipe& operator=(CrashPipe&& other) noexcept;
    CrashPipe(const CrashPipe&) = delete;
    CrashPipe& operator=(const CrashPipe&) = delete;

    // The end the guard reads, or -1 once closed.
    int read_fd() const { return read_fd_; }
    // The end the crash handler writes, or -1 in an object moved from.
    int write_fd() const { return write_fd_; }

    // Closes the read end, once the registration has handed the guard a copy of it, so that the
    // guard holds the only reader.
    void close_read();

private:
    int read_fd_ = -1;
    int write_fd_ = -1;
};

// A new pipe with both ends close-on-exec (pipe2 with O_CLOEXEC), so no program the IDE starts
// holds either end. The read end goes to the guard at registration; the write end stays in the
// IDE for install_crash_handler(). An error reads "Could not make the crash pipe: REASON".
Result<CrashPipe> make_crash_pipe();

// Installs the crash handler, which writes a CrashRecord down the pipe whose write end is
// `write_fd` when the process gets SIGSEGV, SIGBUS, SIGILL, SIGFPE or SIGABRT. The handler keeps a
// copy of `write_fd` of its own (F_DUPFD_CLOEXEC), so the CrashPipe may go at any time: its number
// may then name another file, which the handler never writes. The copy does not wait (O_NONBLOCK;
// a flag of the pipe's write end, which nothing else writes): when the pipe is full the record is
// lost and the process still ends at once. It calls backtrace() once first, since its first call
// loads libgcc, which a signal handler must not do. It gives the calling thread (the IDE's
// main thread) an alternate signal stack, a static buffer of 64 KiB, so that a stack overflow
// still reaches the handler; other threads have none, and a stack overflow in one of them ends
// the process without a record. The handler fills a static record and writes it with no frames
// (kept when the unwinding faults on a damaged stack), calls backtrace() into it, writes it again
// whole, each with one write() (tried again when a signal cuts it short), and raises the signal
// again, so the process ends as it would have without the handler (no core dump: the IDE turns
// dumping off); the guard keeps the last whole record. Only the first thread that crashes fills
// and writes (a flag taken without a lock); another that crashes meanwhile waits up to a second
// for it to end the process, then raises its own signal. It allocates nothing, takes no lock and
// calls nothing but backtrace(), write(), nanosleep() and raise(); SIGPIPE is blocked while it
// runs, so a guard that has gone does not change how the process ends. Each handler is reset to the
// default as it starts (SA_RESETHAND) and the five signals are blocked while it runs, so a second
// crash inside it ends the process. Installing again replaces the copy (the old one is closed). An
// error reads "Could not install the crash handler: WHAT: REASON", WHAT the call that failed; a
// failed copy leaves the handler as it was.
Status install_crash_handler(int write_fd);

// Puts the default actions of the five signals back and closes the handler's copy of the write
// end, so a crash ends the process with no record. Nothing to do when none is installed.
void uninstall_crash_handler();

} // namespace vermilion
