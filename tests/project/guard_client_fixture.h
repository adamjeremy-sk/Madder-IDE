// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fixture of the client's tests: a fake guard on a private bus, a connection to it, a client
// whose every event is written into a log, and the descriptors that lead to a file.

#pragma once

#include <fcntl.h>
#include <gio/gio.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "fake_guard.h"
#include "guard_test_values.h"
#include "project/guard_client.h"

namespace vermilion {

// The descriptors of this process that lead to `target`, as /proc/self/fd/N's link names it.
inline int descriptors_to(const std::string& target) {
    GDir* dir = g_dir_open("/proc/self/fd", 0, nullptr);
    int count = 0;
    const char* name = nullptr;
    while (dir != nullptr && (name = g_dir_read_name(dir)) != nullptr) {
        g_autofree char* link =
            g_file_read_link((std::string("/proc/self/fd/") + name).c_str(), nullptr);
        count += link != nullptr && target == link ? 1 : 0;
    }
    g_dir_close(dir);
    return count;
}

inline std::string link_of(int fd) {
    g_autofree char* link =
        g_file_read_link(("/proc/self/fd/" + std::to_string(fd)).c_str(), nullptr);
    return link != nullptr ? link : "";
}

class GuardClientTest : public ::testing::Test {
protected:
    void SetUp() override {
        connection_ = guard_.connect();
        ASSERT_NE(connection_, nullptr);
    }

    void TearDown() override {
        client_.reset();
        fake_guard::iterate_for(20);
        g_clear_object(&connection_);
    }

    // A client of the IDE ide_ describes, with every event written into log_.
    void make_client() {
        GuardClientEvents on;
        on.crash_pipe = [this](int fd) {
            log_.push_back("crash_pipe");
            old_pipe_open_.push_back(pipes_.empty() || ::fcntl(pipes_.back(), F_GETFD) != -1);
            pipes_.push_back(fd);
        };
        on.registered = [this] { log_.push_back("registered " + client_->id()); };
        on.guard_lost = [this] { log_.push_back("lost"); };
        on.refused = [this](const std::string& digits, const std::string& reason) {
            log_.push_back("refused " + digits + ": " + reason);
        };
        on.countdown = [this](std::uint32_t seconds, const std::vector<std::string>& programs) {
            std::string names;
            for (const std::string& program : programs) {
                names += " " + program;
            }
            log_.push_back("countdown " + std::to_string(seconds) + names);
        };
        on.countdown_cancelled = [this] { log_.push_back("cancelled"); };
        on.lock_now = [this](GuardLockReason reason, std::uint32_t serial) {
            log_.push_back(std::string("lock_now ") + guard_lock_reason_name(reason) + " " +
                           std::to_string(serial));
        };
        on.locked = [this](const std::string& digits, bool locked, const std::string& message) {
            log_.push_back("locked " + digits + (locked ? " yes " : " no ") + message);
        };
        on.cover = [this] { log_.push_back("cover"); };
        client_ = std::make_unique<GuardClient>(connection_, ide_, std::move(on),
                                                [this] { return now_us_; });
    }

    // make_client(), then waits for its registration.
    void start() {
        make_client();
        ASSERT_TRUE(fake_guard::iterate_until([this] { return client_->registered(); }));
    }

    // Every call sent before has reached the guard (one connection keeps its messages in order).
    void barrier() { ASSERT_TRUE(client_->ping(5000)); }

    // The calls of `method` the fake received, their arguments as GLib prints them.
    std::vector<std::string> calls(const std::string& method) const {
        std::vector<std::string> found;
        for (const fake_guard::Call& call : guard_.calls()) {
            if (call.method == method) {
                found.push_back(call.arguments);
            }
        }
        return found;
    }

    bool logged(const std::string& line) const {
        return std::find(log_.begin(), log_.end(), line) != log_.end();
    }

    fake_guard::FakeGuard guard_;
    GuardIde ide_ = guard_test::sample_ide(); // what the client is made with
    GDBusConnection* connection_ = nullptr;
    std::unique_ptr<GuardClient> client_;
    std::vector<std::string> log_;
    std::vector<int> pipes_;
    std::vector<bool> old_pipe_open_; // at each crash_pipe event: the pipe before it still open
    std::int64_t now_us_ = 1000000;
};

} // namespace vermilion
