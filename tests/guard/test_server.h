// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Display servers the guard's tests start as their own children (a private Xvfb, a headless sway,
// the stand-in compositor), so a test can end a display under an idle source; and the temporary
// folder they run in.

#pragma once

#include <gtest/gtest.h>
#include <sys/types.h>

#include <string>
#include <vector>

namespace guard_test {

// Whether `program` is found on the PATH.
bool installed(const std::string& program);

// How many sockets the test program has open: a connection closed on a worker shows here. (GLib's
// own descriptors, which its first worker thread opens, are not sockets.)
int open_sockets();

// One server the test started. It is killed and waited for when the object goes, or by end(); only
// this child is ever signalled, and only before it is waited for.
class TestServer {
public:
    TestServer() = default;
    ~TestServer();
    TestServer(const TestServer&) = delete;
    TestServer& operator=(const TestServer&) = delete;

    // Starts Xvfb on a display it picks itself (-displayfd), with no TCP, no socket file (only
    // Linux's abstract socket, which Xlib tries first, so a kill leaves nothing in
    // /tmp/.X11-unix) and no reset when its last client leaves; the display's name (":N") once it
    // accepts clients, or empty.
    std::string start_xvfb();
    // Starts a headless sway (no input devices, the pixman renderer, no Xwayland) with
    // `runtime_dir` as its XDG_RUNTIME_DIR; the absolute path of its socket once it has made it,
    // or empty when none came.
    std::string start_sway(const std::string& runtime_dir);
    // Starts the tests' stand-in compositor (vermilion_guard_test_compositor) on the socket
    // `socket`; true once it listens there.
    bool start_compositor(const std::string& socket);
    // Sends `signal` to the server: to the stand-in compositor, SIGUSR1 is input and SIGUSR2 takes
    // its seat away.
    void send(int signal);
    // Stops the server (SIGSTOP), so that it accepts connections but answers none; or, with
    // `paused` false, lets it go on (SIGCONT).
    void pause(bool paused);
    // Kills the server and waits for it.
    void end();

private:
    bool spawn(const std::vector<std::string>& argv, char** environment, int pass_fd);

    pid_t pid_ = -1; // not yet waited for
};

// A listening socket that never answers: a connection to it succeeds, as it waits in the backlog,
// and then nothing comes, as from a program that wants to hold the guard. Closed when it goes.
class SilentSocket {
public:
    SilentSocket() = default;
    ~SilentSocket() { close(); }
    SilentSocket(const SilentSocket&) = delete;
    SilentSocket& operator=(const SilentSocket&) = delete;

    // Listens at `name`: a path, or with `abstract` a name in Linux's abstract namespace, which
    // touches no file. False when the name is taken.
    bool listen(const std::string& name, bool abstract);
    // Closes it: the connections waiting in it end.
    void close();

private:
    int fd_ = -1;
};

// Each test gets a folder of its own, root_ (mode 0700, as a runtime folder must be), removed
// afterwards with whatever its servers left there.
class ServerFolderTest : public ::testing::Test {
protected:
    void SetUp() override;
    void TearDown() override;

    std::string root_;
};

} // namespace guard_test
