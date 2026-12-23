// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The trace tests' temporary home: made, pointed at, and removed with the variables put back.

#include "trace_fixture.h"

#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <fstream>
#include <iterator>

namespace guard_test {

void TraceTest::SetUp() {
    gchar* made = g_dir_make_tmp("vermilion-guard-XXXXXX", nullptr);
    ASSERT_NE(made, nullptr);
    root_ = std::filesystem::canonical(made).string();
    g_free(made);
    const std::pair<const char*, const char*> places[] = {
        {"HOME", ""},
        {"XDG_CACHE_HOME", "/cache"},
        {"XDG_DATA_HOME", "/data"},
        {"XDG_CONFIG_HOME", "/config"},
        {"XDG_STATE_HOME", "/state"},
        {"XDG_RUNTIME_DIR", "/run"},
    };
    for (const auto& [name, below] : places) {
        const char* before = g_getenv(name);
        saved_.emplace_back(name,
                            before != nullptr ? std::optional<std::string>(before) : std::nullopt);
        g_setenv(name, (root_ + below).c_str(), TRUE);
    }
}

void TraceTest::TearDown() {
    for (const auto& [name, before] : saved_) {
        if (before) {
            g_setenv(name.c_str(), before->c_str(), TRUE);
        } else {
            g_unsetenv(name.c_str());
        }
    }
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
}

void TraceTest::make_file(const std::string& name, const std::string& bytes) const {
    std::filesystem::create_directories(std::filesystem::path(at(name)).parent_path());
    std::ofstream out(at(name), std::ios::binary | std::ios::trunc);
    out << bytes;
}

void TraceTest::make_folder(const std::string& name) const {
    std::filesystem::create_directories(at(name));
}

void TraceTest::make_link(const std::string& name, const std::string& target) const {
    std::filesystem::create_directories(std::filesystem::path(at(name)).parent_path());
    ASSERT_EQ(::symlink(target.c_str(), at(name).c_str()), 0);
}

bool TraceTest::exists(const std::string& name) const {
    struct stat st {};
    return ::lstat(at(name).c_str(), &st) == 0;
}

std::optional<std::string> TraceTest::bytes_of(const std::string& name) const {
    std::ifstream in(at(name), std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    return std::string(std::istreambuf_iterator<char>(in), {});
}

ino_t TraceTest::inode_of(const std::string& name) const {
    struct stat st {};
    return ::lstat(at(name).c_str(), &st) == 0 ? st.st_ino : 0;
}

unsigned TraceTest::mode_of(const std::string& name) const {
    struct stat st {};
    EXPECT_EQ(::lstat(at(name).c_str(), &st), 0);
    return st.st_mode & 07777u;
}

} // namespace guard_test
