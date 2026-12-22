// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The crash pipe made, and the crash handler that writes the record down it.

#include "project/crash_pipe.h"

#include <execinfo.h>
#include <fcntl.h>
#include <glib.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>

#include "project/crash_record.h"

namespace vermilion {

namespace {

// What the handler uses, all static, so that it allocates nothing.
constexpr std::size_t kAltStackBytes = 64 * 1024;
alignas(16) char g_alt_stack[kAltStackBytes];
CrashRecord g_record;
void* g_frames[kCrashFrames];
// The handler's own copy of the write end, or -1: never a number some other file may take.
volatile sig_atomic_t g_write_fd = -1;

void close_fd(int& fd) {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

// Set by the first thread that crashes: only it fills and writes the record.
std::atomic_flag g_taken = ATOMIC_FLAG_INIT;
// How long a thread that crashes while another writes its record lets that one end the process.
constexpr int kWaitSteps = 100;
constexpr long kWaitStepNs = 10 * 1000 * 1000;

// The record written to `fd` with one write() (tried again when a signal cuts it short).
void write_record(int fd) {
    while (fd >= 0 && ::write(fd, &g_record, sizeof g_record) < 0 && errno == EINTR) {
    }
}

void on_crash(int signal, siginfo_t* info, void* /*context*/) {
    if (g_taken.test_and_set()) {
        const timespec step{0, kWaitStepNs};
        for (int i = 0; i < kWaitSteps; ++i) {
            ::nanosleep(&step, nullptr);
        }
        ::raise(signal);
        return;
    }
    const int fd = g_write_fd;
    g_record.signal = signal;
    g_record.code = info->si_code;
    // si_addr holds an address only when the kernel raised the signal; a signal sent by a call,
    // as abort() sends SIGABRT, holds the sender's pid and uid there instead.
    g_record.fault_address =
        info->si_code > 0 ? reinterpret_cast<std::uintptr_t>(info->si_addr) : 0;
    g_record.frame_count = 0;
    write_record(fd); // kept when the unwinding below faults on a damaged stack
    const int count = backtrace(g_frames, static_cast<int>(kCrashFrames));
    g_record.frame_count = count > 0 ? static_cast<std::uint32_t>(count) : 0;
    for (int i = 0; i < count; ++i) {
        g_record.frames[i] = reinterpret_cast<std::uintptr_t>(g_frames[i]);
    }
    write_record(fd);
    ::raise(signal);
}

// Puts `fd` in the handler's place and closes the copy it had.
void take_fd(int fd) {
    const int old = g_write_fd;
    g_write_fd = fd;
    if (old >= 0) {
        ::close(old);
    }
}

Status not_installed(const char* what) {
    return Status::err(Error{std::string("Could not install the crash handler: ") + what + ": " +
                             g_strerror(errno)});
}

} // namespace

CrashPipe::~CrashPipe() {
    close_fd(read_fd_);
    close_fd(write_fd_);
}

CrashPipe::CrashPipe(CrashPipe&& other) noexcept
    : read_fd_(other.read_fd_), write_fd_(other.write_fd_) {
    other.read_fd_ = -1;
    other.write_fd_ = -1;
}

CrashPipe& CrashPipe::operator=(CrashPipe&& other) noexcept {
    if (this != &other) {
        close_fd(read_fd_);
        close_fd(write_fd_);
        read_fd_ = other.read_fd_;
        write_fd_ = other.write_fd_;
        other.read_fd_ = -1;
        other.write_fd_ = -1;
    }
    return *this;
}

void CrashPipe::close_read() {
    close_fd(read_fd_);
}

Result<CrashPipe> make_crash_pipe() {
    int ends[2] = {-1, -1};
    if (::pipe2(ends, O_CLOEXEC) != 0) {
        return Result<CrashPipe>::err(
            Error{std::string("Could not make the crash pipe: ") + g_strerror(errno)});
    }
    return Result<CrashPipe>::ok(CrashPipe(ends[0], ends[1]));
}

Status install_crash_handler(int write_fd) {
    void* first[1];
    backtrace(first, 1);
    const int own = ::fcntl(write_fd, F_DUPFD_CLOEXEC, 0);
    if (own < 0) {
        return not_installed("fcntl");
    }
    const int flags = ::fcntl(own, F_GETFL);
    if (flags < 0 || ::fcntl(own, F_SETFL, flags | O_NONBLOCK) != 0) {
        const Status failed = not_installed("fcntl");
        ::close(own);
        return failed;
    }
    take_fd(own);
    std::memcpy(g_record.magic, kCrashMagic, sizeof kCrashMagic);
    g_record.version = kCrashVersion;

    stack_t stack{};
    stack.ss_sp = g_alt_stack;
    stack.ss_size = sizeof g_alt_stack;
    if (::sigaltstack(&stack, nullptr) != 0) {
        return not_installed("sigaltstack");
    }
    struct sigaction action {};
    action.sa_sigaction = on_crash;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_RESETHAND;
    sigemptyset(&action.sa_mask);
    sigaddset(&action.sa_mask, SIGPIPE);
    for (const int signal : kCrashSignals) {
        sigaddset(&action.sa_mask, signal);
    }
    for (const int signal : kCrashSignals) {
        if (::sigaction(signal, &action, nullptr) != 0) {
            return not_installed("sigaction");
        }
    }
    return ok_status();
}

void uninstall_crash_handler() {
    struct sigaction action {};
    action.sa_handler = SIG_DFL;
    sigemptyset(&action.sa_mask);
    for (const int signal : kCrashSignals) {
        ::sigaction(signal, &action, nullptr);
    }
    take_fd(-1);
}

} // namespace vermilion
