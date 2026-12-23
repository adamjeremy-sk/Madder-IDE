// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The stand-in IDE (test_ide.cpp) as a child process of a test of the guard's service: started
// with a container open, told to crash or to quit, and waited for.

#pragma once

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <string>
#include <vector>

#include "project/guard_protocol.h"

namespace guard_test {

// The stand-in IDE, started by the test with pipes on its standard input and output; it dies
// with the test.
class ChildIde {
public:
    explicit ChildIde(const std::vector<std::string>& arguments) {
        std::vector<char*> argv;
        for (const std::string& argument : arguments) {
            argv.push_back(const_cast<char*>(argument.c_str()));
        }
        argv.push_back(nullptr);
        GError* error = nullptr;
        started_ = g_spawn_async_with_pipes(
            nullptr, argv.data(), nullptr, G_SPAWN_DO_NOT_REAP_CHILD,
            [](gpointer) { ::prctl(PR_SET_PDEATHSIG, SIGKILL); }, nullptr, &pid_, &input_, &output_,
            nullptr, &error);
        g_clear_error(&error);
        if (started_) {
            ::fcntl(output_, F_SETFL, ::fcntl(output_, F_GETFL) | O_NONBLOCK);
        }
    }
    // The same, on `bus`, with `container` open.
    ChildIde(const std::string& bus, const vermilion::GuardContainer& container)
        : ChildIde({VERMILION_GUARD_TEST_IDE, bus, container.file, std::to_string(container.device),
                    std::to_string(container.inode), container.loop, container.cleartext,
                    container.mount, container.digits, container.fs_uuid}) {}
    ~ChildIde() {
        if (input_ >= 0) {
            ::close(input_); // it exits when its input closes
        }
        if (output_ >= 0) {
            ::close(output_);
        }
        if (started_ && !reaped_) {
            ::waitpid(pid_, nullptr, 0);
        }
    }
    bool started() const { return started_; }
    // What it has written so far.
    const std::string& said() {
        char buffer[256];
        ssize_t got = 0;
        while ((got = ::read(output_, buffer, sizeof buffer)) > 0) {
            said_.append(buffer, static_cast<std::size_t>(got));
        }
        return said_;
    }
    void tell(const std::string& line) {
        const std::string text = line + "\n";
        EXPECT_EQ(::write(input_, text.data(), text.size()), static_cast<ssize_t>(text.size()));
    }
    // Waits for it to end; how it ended.
    int wait() {
        int status = 0;
        EXPECT_EQ(::waitpid(pid_, &status, 0), pid_);
        reaped_ = true;
        return status;
    }

private:
    bool started_ = false;
    bool reaped_ = false;
    GPid pid_ = -1;
    int input_ = -1;
    int output_ = -1;
    std::string said_;
};

} // namespace guard_test
