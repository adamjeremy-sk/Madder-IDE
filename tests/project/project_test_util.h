// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A temporary folder for the project library's tests, with short ways to make, read and look at the
// files in it.

#pragma once

#include <glib.h>
#include <gtest/gtest.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace project_test {

// Each test gets a folder of its own, root_ (its real path), removed afterwards.
class FolderTest : public ::testing::Test {
protected:
    void SetUp() override {
        gchar* made = g_dir_make_tmp("vermilion-project-XXXXXX", nullptr);
        ASSERT_NE(made, nullptr);
        root_ = std::filesystem::canonical(made).string();
        g_free(made);
    }

    void TearDown() override {
        std::error_code ignored;
        std::filesystem::permissions(root_, std::filesystem::perms::owner_all, ignored);
        std::filesystem::remove_all(root_, ignored);
    }

    // The path of `name` in the test's folder.
    std::string at(const std::string& name) const { return root_ + "/" + name; }

    // Makes the folder `name` and those above it.
    void make_folder(const std::string& name) const {
        std::filesystem::create_directories(at(name));
    }

    // Writes `text` as the file `name`, making the folders above it.
    void make_file(const std::string& name, const std::string& text) const {
        std::filesystem::create_directories(std::filesystem::path(at(name)).parent_path());
        std::ofstream out(at(name), std::ios::binary | std::ios::trunc);
        out << text;
    }

    // Makes `name` a link to `target` (as given: a relative one is read from the link's folder).
    void make_link(const std::string& name, const std::string& target) const {
        std::filesystem::create_directories(std::filesystem::path(at(name)).parent_path());
        ASSERT_EQ(::symlink(target.c_str(), at(name).c_str()), 0);
    }

    // The text of the file `name`, links followed; "<none>" when it cannot be read.
    std::string text_of(const std::string& name) const {
        std::ifstream in(at(name), std::ios::binary);
        if (!in) {
            return "<none>";
        }
        return std::string(std::istreambuf_iterator<char>(in), {});
    }

    // The names in the folder `name`, sorted.
    std::vector<std::string> names_in(const std::string& name) const {
        std::vector<std::string> names;
        for (const auto& entry : std::filesystem::directory_iterator(at(name))) {
            names.push_back(entry.path().filename().string());
        }
        std::sort(names.begin(), names.end());
        return names;
    }

    // The permission bits of `name`, a link not followed.
    unsigned mode_of(const std::string& name) const {
        struct stat st {};
        EXPECT_EQ(::lstat(at(name).c_str(), &st), 0);
        return st.st_mode & 07777u;
    }

    bool is_link(const std::string& name) const {
        return std::filesystem::is_symlink(std::filesystem::symlink_status(at(name)));
    }

    // What `work` gives while no file can grow past `bytes`, which stands in for a full disk: a
    // longer write stops halfway with "File too large".
    template <typename Work>
    static auto with_small_files(rlim_t bytes, Work work) {
        struct rlimit before {};
        EXPECT_EQ(::getrlimit(RLIMIT_FSIZE, &before), 0);
        struct rlimit small = before;
        small.rlim_cur = bytes;
        auto* handler = std::signal(SIGXFSZ, SIG_IGN);
        EXPECT_EQ(::setrlimit(RLIMIT_FSIZE, &small), 0);
        auto result = work();
        ::setrlimit(RLIMIT_FSIZE, &before);
        std::signal(SIGXFSZ, handler);
        return result;
    }

    std::string root_;
};

} // namespace project_test
