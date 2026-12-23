// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Children the guard's tests start, each holding the test's folder in one way, and that folder:
// the only processes a test may find and end.

#pragma once

#include <gtest/gtest.h>
#include <sys/types.h>

#include <string>
#include <utility>
#include <vector>

#include "apps/vermilion-guard/drive_users.h"

namespace guard_test {

// How a child holds the test's folder.
enum class Hold {
    Nothing,
    Folder, // its working folder is `path`
    File,   // it keeps the file `path` open
    Map,    // it maps the file `path` into its memory, then closes it
    Socket, // it binds a local socket to `path`, then removes the socket's file
    // Held by a second thread alone:
    ThreadFolder, // the thread, with folders of its own (CLONE_FS unshared), works in `path`
    ThreadFile,   // the thread, with a descriptor table of its own, keeps the file `path` open
    LeaderGone,   // the thread keeps the file `path` open, and the main thread has ended
};

// What a child does before it waits to be ended.
struct ChildPlan {
    ChildPlan(Hold how, std::string held, std::string comm = {})
        : hold(how), path(std::move(held)), name(std::move(comm)) {}

    Hold hold;
    std::string path;
    std::string name;          // its comm, when not empty
    bool term_ignored = false; // SIGTERM ignored: only SIGKILL ends it
    bool term_handled = false; // SIGTERM ends it through a handler, with exit status 7
    bool hidden = false;       // dumping turned off: other processes may not look into it
};

// The children a test started. Those not yet waited for are killed and waited for when the set
// goes; only they are ever signalled, and only before they are waited for, so their pids cannot
// have been taken by another process.
class Children {
public:
    Children() = default;
    ~Children();
    Children(const Children&) = delete;
    Children& operator=(const Children&) = delete;

    // Starts a child that does what `plan` says, and returns its pid once it has, or -1.
    pid_t start(const ChildPlan& plan);
    // Waits up to 5 s for the child `pid` to end: its waitpid() status, or -1 when still running.
    int wait_for(pid_t pid);
    // Kills the child `pid` and waits for it: its waitpid() status.
    int end(pid_t pid);
    // Kills the child `pid` and returns once it has ended, without waiting for it: it stays a
    // zombie, so its pid cannot be taken by another process until the set goes.
    void kill_unwaited(pid_t pid);
    // Stops the child `pid` (SIGSTOP) and returns once it has stopped.
    void stop(pid_t pid);
    // Whether the child `pid` has not ended; it is left to be waited for.
    bool running(pid_t pid) const;
    const std::vector<pid_t>& pids() const { return pids_; }

private:
    std::vector<pid_t> pids_; // not yet waited for
};

// The users of `users` whose pid is one of `pids`: a test never ends a process it did not start.
std::vector<vermilion::DriveUser> only_these(const std::vector<vermilion::DriveUser>& users,
                                             const std::vector<pid_t>& pids);

// The user of `users` with the pid `pid`; null when none.
const vermilion::DriveUser* user_of(const std::vector<vermilion::DriveUser>& users, pid_t pid);

// The child `pid` as find_drive_users() would give it, from its /proc/PID/stat, holding `holds`.
vermilion::DriveUser user_for(pid_t pid, unsigned holds);

// Each test gets a folder of its own, root_ (its real path) on the device device_, removed
// afterwards, and its children, ended before the folder goes. own_device_: the folder is on a
// file system where nothing of the test is (not its working folder, not its program), so only its
// children hold it.
class ChildrenTest : public ::testing::Test {
protected:
    void SetUp() override;
    void TearDown() override;

    // The path of `name` in the test's folder.
    std::string at(const std::string& name) const { return root_ + "/" + name; }
    // Writes `text` as the file `name`, making the folders above it.
    void make_file(const std::string& name, const std::string& text) const;

    std::string root_;
    dev_t device_ = 0;
    bool own_device_ = false;
    Children children_;
};

} // namespace guard_test
