// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A temporary home for the tests of the guard's trace cleaning: HOME and the XDG folders pointed
// into it while a test runs, and short ways to make and look at its files.

#pragma once

#include <gtest/gtest.h>
#include <sys/types.h>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace guard_test {

// Each test gets a folder of its own, root_ (its real path), removed afterwards; HOME is root_,
// XDG_CACHE_HOME root_/cache, XDG_DATA_HOME root_/data, XDG_CONFIG_HOME root_/config,
// XDG_STATE_HOME root_/state and XDG_RUNTIME_DIR root_/run until the test ends.
class TraceTest : public ::testing::Test {
protected:
    void SetUp() override;
    void TearDown() override;

    // The path of `name` in the test's folder.
    std::string at(const std::string& name) const { return root_ + "/" + name; }
    // Writes `bytes` as the file `name`, making the folders above it.
    void make_file(const std::string& name, const std::string& bytes) const;
    // Makes the folder `name` and those above it.
    void make_folder(const std::string& name) const;
    // Makes `name` a link to `target`, making the folders above it.
    void make_link(const std::string& name, const std::string& target) const;
    // Whether anything has the name `name` (a link is not followed).
    bool exists(const std::string& name) const;
    // The bytes of the file `name`; none when it cannot be read.
    std::optional<std::string> bytes_of(const std::string& name) const;
    // The inode of `name`, a link not followed; 0 when there is none.
    ino_t inode_of(const std::string& name) const;
    // The permission bits of `name`, a link not followed.
    unsigned mode_of(const std::string& name) const;

    std::string root_;

private:
    std::vector<std::pair<std::string, std::optional<std::string>>> saved_; // the variables before
};

} // namespace guard_test
