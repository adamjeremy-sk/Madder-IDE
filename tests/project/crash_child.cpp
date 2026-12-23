// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The crashing child of the crash pipe's tests, and the reading of its pipes by the test.

#include "crash_child.h"

#include <execinfo.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <string>
#include <thread>

#include "project/crash_pipe.h"

// Outside any namespace, with no inlining, so that the name map names them plainly.
__attribute__((noinline)) void crash_by_null_write() {
    int* volatile target = nullptr;
    *target = 1;
}

__attribute__((noinline)) void crash_by_abort() {
    std::abort();
}

#if defined(__x86_64__)
// A null write once the frame pointer holds garbage, as when a stack overrun hit the saved one.
__attribute__((noinline, optimize("no-omit-frame-pointer"))) void crash_by_bad_frame_pointer() {
    asm volatile("movabs $0x0000400000000000, %%rbp\n\t"
                 "movq $0, %%rax\n\t"
                 "movq %%rax, (%%rax)\n\t" ::
                     : "rax", "memory");
}
#else
void crash_by_bad_frame_pointer() {
    crash_by_null_write();
}
#endif

namespace project_test {

namespace {

constexpr int kWaitMs = 10000;

// The two threads of CrashHow::TwoThreads, each waiting for the other before it raises.
std::atomic<int> g_both_ready{0};

void* raise_when_both_ready(void*) {
    g_both_ready.fetch_add(1);
    while (g_both_ready.load() < 2) {
    }
    ::raise(SIGILL);
    return nullptr;
}

[[noreturn]] void crash_two_threads() {
    pthread_t other;
    if (::pthread_create(&other, nullptr, raise_when_both_ready, nullptr) != 0) {
        ::_exit(94);
    }
    g_both_ready.fetch_add(1);
    while (g_both_ready.load() < 2) {
    }
    ::raise(SIGFPE);
    ::_exit(95);
}

// A copy of the read end for the test, which then closes its CrashPipe: the child then holds the
// only write end, so reading ends when the child has gone. -1 when the read end was closed.
int take_reader(vermilion::CrashPipe& pipe) {
    const int reader = pipe.read_fd() < 0 ? -1 : ::fcntl(pipe.read_fd(), F_DUPFD_CLOEXEC, 0);
    pipe = vermilion::CrashPipe(-1, -1);
    return reader;
}

// Fills the pipe whose write end is `write_fd` to the last byte, through a description of its own
// that does not wait, so the pipe's other writers still would.
void fill_pipe(int write_fd) {
    const std::string own = "/proc/self/fd/" + std::to_string(write_fd);
    const int filler = ::open(own.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC);
    const std::string page(4096, 'f');
    while (filler >= 0 && ::write(filler, page.data(), page.size()) > 0) {
    }
    while (filler >= 0 && ::write(filler, "f", 1) == 1) {
    }
    if (filler >= 0) {
        ::close(filler);
    }
}

// Waits up to kWaitMs for the child `pid`, then kills it; whether it ended by itself.
bool wait_child(pid_t pid, int& status) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kWaitMs);
    while (std::chrono::steady_clock::now() < deadline) {
        if (::waitpid(pid, &status, WNOHANG) == pid) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ::kill(pid, SIGKILL);
    ::waitpid(pid, &status, 0);
    return false;
}

// Everything that arrives on `fd` until its writers have gone or the wait ends; closes `fd`.
std::string read_all(int fd) {
    std::string bytes;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kWaitMs);
    while (fd >= 0 && std::chrono::steady_clock::now() < deadline) {
        pollfd ready{fd, POLLIN, 0};
        if (::poll(&ready, 1, 100) <= 0) {
            continue;
        }
        char buffer[4096];
        const ssize_t got = ::read(fd, buffer, sizeof buffer);
        if (got < 0 && errno == EINTR) {
            continue;
        }
        if (got <= 0) {
            break;
        }
        bytes.append(buffer, static_cast<std::size_t>(got));
    }
    if (fd >= 0) {
        ::close(fd);
    }
    return bytes;
}

[[noreturn]] void run_child(vermilion::CrashPipe& first, vermilion::CrashPipe& second,
                            const CrashPlan& plan) {
    ::prctl(PR_SET_DUMPABLE, 0, 0, 0, 0);
    first.close_read();
    second.close_read();
    if (plan.install_twice && !vermilion::install_crash_handler(first.write_fd())) {
        ::_exit(90);
    }
    if (!vermilion::install_crash_handler(second.write_fd())) {
        ::_exit(91);
    }
    if (plan.uninstall) {
        vermilion::uninstall_crash_handler();
    }
    if (!plan.file_after.empty()) { // the new file takes the old write end's number
        const int old = second.write_fd();
        first = vermilion::CrashPipe(-1, -1);
        second = vermilion::CrashPipe(-1, -1);
        const int file = ::open(plan.file_after.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (file < 0 || (file != old && ::dup2(file, old) != old) ||
            ::write(old, "text\n", 5) != 5) {
            ::_exit(93);
        }
    }
    if (plan.how == CrashHow::NullWrite) {
        crash_by_null_write();
    } else if (plan.how == CrashHow::Abort) {
        crash_by_abort();
    } else if (plan.how == CrashHow::BadFramePointer) {
        crash_by_bad_frame_pointer();
    } else {
        crash_two_threads();
    }
    ::_exit(92);
}

} // namespace

CrashedChild crash_child(const CrashPlan& plan) {
    // The handler's first backtrace() loads libgcc; done here, the forked child never has to.
    void* warm[1];
    backtrace(warm, 1);
    auto first = vermilion::make_crash_pipe();
    auto second = vermilion::make_crash_pipe();
    CrashedChild child;
    if (!first || !second) {
        return child;
    }
    if (plan.reader_gone) {
        first.value().close_read();
        second.value().close_read();
    }
    if (plan.pipe_full) {
        fill_pipe(second.value().write_fd());
    }
    const pid_t pid = ::fork();
    if (pid == 0) {
        run_child(first.value(), second.value(), plan);
    }
    const int first_reader = take_reader(first.value());
    const int second_reader = take_reader(second.value());
    if (pid < 0) {
        ::close(first_reader);
        ::close(second_reader);
        return child;
    }
    if (plan.pipe_full) { // nothing is read until the child has gone, so the pipe stays full
        child.ended = wait_child(pid, child.status);
    }
    child.second = read_all(second_reader);
    child.first = read_all(first_reader);
    if (!plan.pipe_full) {
        child.ended = wait_child(pid, child.status);
    }
    return child;
}

std::vector<vermilion::Result<vermilion::CrashRecord>> records_of(const std::string& bytes) {
    std::vector<vermilion::Result<vermilion::CrashRecord>> records;
    constexpr std::size_t kSize = sizeof(vermilion::CrashRecord);
    for (std::size_t at = 0; at + kSize <= bytes.size(); at += kSize) {
        records.push_back(vermilion::parse_crash_record(bytes.substr(at, kSize)));
    }
    return records;
}

} // namespace project_test
