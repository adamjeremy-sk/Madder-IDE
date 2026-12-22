// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's test children, forked, holding the test's folder (some through a second thread),
// then waiting; and that folder.

#include "test_children.h"

#include <fcntl.h>
#include <glib.h>
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <csignal>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

namespace guard_test {
namespace {

void exit_by_handler(int) {
    ::_exit(7);
}

// Takes the hold `plan` asks for; false when it could not.
bool take_hold(const ChildPlan& plan) {
    if (plan.hold == Hold::Folder) {
        return ::chdir(plan.path.c_str()) == 0;
    }
    if (plan.hold == Hold::Nothing) {
        return true;
    }
    if (plan.hold == Hold::Socket) {
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        g_strlcpy(address.sun_path, plan.path.c_str(), sizeof address.sun_path);
        const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);
        return fd >= 0 &&
               ::bind(fd, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0 &&
               ::unlink(plan.path.c_str()) == 0;
    }
    const int fd = ::open(plan.path.c_str(), O_RDONLY);
    if (fd < 0 || plan.hold == Hold::File) {
        return fd >= 0;
    }
    const bool mapped = ::mmap(nullptr, 1, PROT_READ, MAP_SHARED, fd, 0) != MAP_FAILED;
    ::close(fd);
    return mapped;
}

// Whether the main thread of this process has ended: its state in /proc/self/stat is Z.
bool main_thread_ended() {
    char text[512] = {};
    const int fd = ::open("/proc/self/stat", O_RDONLY | O_CLOEXEC);
    const ssize_t length = fd >= 0 ? ::read(fd, text, sizeof text - 1) : -1;
    if (fd >= 0) {
        ::close(fd);
    }
    const char* close = length > 0 ? std::strrchr(text, ')') : nullptr;
    return close != nullptr && close[1] == ' ' && close[2] == 'Z';
}

// What a thread that holds the folder is given.
struct ThreadPlan {
    const ChildPlan* plan;
    int ready;
};

// A second thread: takes the thread's hold, waits for the main thread to end when the plan says
// so, says it is ready, and waits.
void* hold_in_thread(void* data) {
    const ThreadPlan& thread = *static_cast<const ThreadPlan*>(data);
    const ChildPlan& plan = *thread.plan;
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);
    const bool held = plan.hold == Hold::ThreadFolder
                          ? ::unshare(CLONE_FS) == 0 && ::chdir(plan.path.c_str()) == 0
                          : (plan.hold != Hold::ThreadFile || ::unshare(CLONE_FILES) == 0) &&
                                ::open(plan.path.c_str(), O_RDONLY) >= 0;
    for (int tries = 0; plan.hold == Hold::LeaderGone && !main_thread_ended(); ++tries) {
        if (tries == 500) {
            ::_exit(1);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    const char byte = 'r';
    if (!held || ::write(thread.ready, &byte, 1) != 1) {
        ::_exit(1);
    }
    for (;;) {
        ::pause();
    }
}

// Whether the plan's hold is a second thread's.
bool by_thread(const ChildPlan& plan) {
    return plan.hold == Hold::ThreadFolder || plan.hold == Hold::ThreadFile ||
           plan.hold == Hold::LeaderGone;
}

// The child: dies with the test, takes its hold, says it is ready on `ready`, and waits.
[[noreturn]] void run_child(const ChildPlan& plan, pid_t test, int ready) {
    ::prctl(PR_SET_PDEATHSIG, SIGKILL);
    if (::getppid() != test || (!by_thread(plan) && !take_hold(plan))) {
        ::_exit(1);
    }
    if (!plan.name.empty()) {
        ::prctl(PR_SET_NAME, plan.name.c_str());
    }
    std::signal(SIGTERM, plan.term_ignored   ? SIG_IGN
                         : plan.term_handled ? exit_by_handler
                                             : SIG_DFL);
    sigset_t none;
    sigemptyset(&none);
    ::sigprocmask(SIG_SETMASK, &none, nullptr);
    if (plan.hidden) {
        ::prctl(PR_SET_DUMPABLE, 0);
    }
    static ThreadPlan thread;
    thread = {&plan, ready};
    pthread_t holder;
    const char byte = 'r';
    if (by_thread(plan) ? ::pthread_create(&holder, nullptr, hold_in_thread, &thread) != 0
                        : ::write(ready, &byte, 1) != 1) {
        ::_exit(1);
    }
    if (plan.hold == Hold::LeaderGone) {
        // The main thread alone ends (not pthread_exit(), which would unwind through the test).
        ::syscall(SYS_exit, 0);
    }
    for (;;) {
        ::pause();
    }
}

} // namespace

Children::~Children() {
    for (const pid_t pid : pids_) {
        ::kill(pid, SIGKILL);
        ::waitpid(pid, nullptr, 0);
    }
}

pid_t Children::start(const ChildPlan& plan) {
    int ready[2];
    if (::pipe2(ready, O_CLOEXEC) != 0) {
        return -1;
    }
    const pid_t test = ::getpid();
    const pid_t pid = ::fork();
    if (pid == 0) {
        ::close(ready[0]);
        run_child(plan, test, ready[1]);
    }
    ::close(ready[1]);
    char byte = 0;
    const bool started = pid > 0 && ::read(ready[0], &byte, 1) == 1;
    ::close(ready[0]);
    if (pid > 0) {
        pids_.push_back(pid);
    }
    if (pid > 0 && !started) {
        end(pid);
    }
    return started ? pid : -1;
}

int Children::wait_for(pid_t pid) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        int status = 0;
        if (::waitpid(pid, &status, WNOHANG) == pid) {
            pids_.erase(std::remove(pids_.begin(), pids_.end(), pid), pids_.end());
            return status;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return -1;
}

int Children::end(pid_t pid) {
    int status = -1;
    if (std::find(pids_.begin(), pids_.end(), pid) != pids_.end()) {
        ::kill(pid, SIGKILL);
        ::waitpid(pid, &status, 0);
        pids_.erase(std::remove(pids_.begin(), pids_.end(), pid), pids_.end());
    }
    return status;
}

void Children::kill_unwaited(pid_t pid) {
    if (std::find(pids_.begin(), pids_.end(), pid) != pids_.end()) {
        ::kill(pid, SIGKILL);
        siginfo_t info{};
        ::waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOWAIT);
    }
}

void Children::stop(pid_t pid) {
    if (std::find(pids_.begin(), pids_.end(), pid) != pids_.end()) {
        ::kill(pid, SIGSTOP);
        siginfo_t info{};
        ::waitid(P_PID, static_cast<id_t>(pid), &info, WSTOPPED);
    }
}

bool Children::running(pid_t pid) const {
    siginfo_t info{};
    return ::waitid(P_PID, static_cast<id_t>(pid), &info, WEXITED | WNOHANG | WNOWAIT) == 0 &&
           info.si_pid == 0;
}

std::vector<vermilion::DriveUser> only_these(const std::vector<vermilion::DriveUser>& users,
                                             const std::vector<pid_t>& pids) {
    std::vector<vermilion::DriveUser> mine;
    for (const vermilion::DriveUser& user : users) {
        if (std::find(pids.begin(), pids.end(), user.pid) != pids.end()) {
            mine.push_back(user);
        }
    }
    return mine;
}

const vermilion::DriveUser* user_of(const std::vector<vermilion::DriveUser>& users, pid_t pid) {
    for (const vermilion::DriveUser& user : users) {
        if (user.pid == pid) {
            return &user;
        }
    }
    return nullptr;
}

vermilion::DriveUser user_for(pid_t pid, unsigned holds) {
    const std::optional<vermilion::ProcStat> stat = vermilion::read_proc_stat("/proc", pid);
    EXPECT_TRUE(stat.has_value());
    return {pid, stat ? stat->comm : "", stat ? stat->start_time : 0, holds};
}

void ChildrenTest::SetUp() {
    // In /dev/shm when it is a file system apart from the test's working folder and program.
    struct stat shm {};
    struct stat here {};
    struct stat program {};
    own_device_ = ::stat("/dev/shm", &shm) == 0 && ::access("/dev/shm", W_OK) == 0 &&
                  ::stat(".", &here) == 0 && ::stat("/proc/self/exe", &program) == 0 &&
                  shm.st_dev != here.st_dev && shm.st_dev != program.st_dev;
    std::string made =
        std::string(own_device_ ? "/dev/shm" : g_get_tmp_dir()) + "/vermilion-guard-XXXXXX";
    ASSERT_NE(g_mkdtemp(made.data()), nullptr);
    root_ = std::filesystem::canonical(made).string();
    struct stat info {};
    ASSERT_EQ(::stat(root_.c_str(), &info), 0);
    device_ = info.st_dev;
}

void ChildrenTest::TearDown() {
    for (const pid_t pid : std::vector<pid_t>(children_.pids())) {
        children_.end(pid);
    }
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
}

void ChildrenTest::make_file(const std::string& name, const std::string& text) const {
    std::filesystem::create_directories(std::filesystem::path(at(name)).parent_path());
    std::ofstream out(at(name), std::ios::binary | std::ios::trunc);
    out << text;
}

} // namespace guard_test
