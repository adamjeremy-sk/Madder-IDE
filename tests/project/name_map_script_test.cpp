// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for tools/name_map.sh on the test program itself, and for the whole naming of a crash: a
// return address placed in the program's maps and named by its map. They skip without nm or
// without readelf.

#include <execinfo.h>
#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "crash_child.h"
#include "project/crash_record.h"
#include "project/elf_build_id.h"
#include "project/name_map.h"
#include "project/process_maps.h"
#include "project_test_util.h"

// Outside any namespace and never inlined, so the map names it plainly: the frames of its
// backtrace(), the innermost first.
__attribute__((noinline)) int take_backtrace_here(void** frames, int size) {
    const int count = backtrace(frames, size);
    return count > 0 ? count : 0;
}

namespace {

using vermilion::MapsEntry;
using vermilion::NameMap;

class NameMapScriptTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        for (const char* tool : {"nm", "readelf"}) {
            gchar* found = g_find_program_in_path(tool);
            if (found == nullptr) {
                GTEST_SKIP() << tool << " is not installed";
            }
            g_free(found);
        }
        project_test::FolderTest::SetUp();
        self_ = std::filesystem::read_symlink("/proc/self/exe").string();
        program_ = ::open("/proc/self/exe", O_RDONLY | O_CLOEXEC);
        ASSERT_GE(program_, 0);
    }

    void TearDown() override {
        if (program_ >= 0) {
            ::close(program_);
        }
        project_test::FolderTest::TearDown();
    }

    // Runs the script on `exe` into `out`: its exit status, or -1 when it could not be run.
    static int run_script(const std::string& exe, const std::string& out) {
        const gchar* argv[] = {VERMILION_NAME_MAP_SCRIPT, exe.c_str(), out.c_str(), nullptr};
        gint status = 0;
        if (!g_spawn_sync(nullptr, const_cast<gchar**>(argv), nullptr, G_SPAWN_STDERR_TO_DEV_NULL,
                          nullptr, nullptr, nullptr, nullptr, &status, nullptr)) {
            return -1;
        }
        return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    }

    // The map of the test program, made by the script and read back.
    std::optional<NameMap> own_map() {
        EXPECT_EQ(run_script(self_, at("self.names")), 0);
        auto map = vermilion::read_name_map(at("self.names"), program_);
        EXPECT_TRUE(map) << map.error().message;
        if (!map) {
            return std::nullopt;
        }
        return std::move(map).value();
    }

    // The name of the function that `address` of this process (or of a child forked from it)
    // returns into, or "" when the program's map does not name it.
    std::string name_of(const NameMap& map, std::uint64_t address) {
        std::ifstream in("/proc/self/maps");
        const std::string text((std::istreambuf_iterator<char>(in)), {});
        const auto maps = vermilion::parse_process_maps(text);
        EXPECT_TRUE(maps) << maps.error().message;
        const auto place = maps ? vermilion::locate(maps.value(), address) : std::nullopt;
        if (!place || place->path != self_) {
            return "";
        }
        const auto function = map.lookup(place->offset - 1);
        return function ? function->name : "";
    }

    std::string self_; // the test program's real path
    int program_ = -1;
};

TEST_F(NameMapScriptTest, MapsTheTestProgramWithItsBuildId) {
    const std::optional<NameMap> map = own_map();
    ASSERT_TRUE(map);
    const auto id = vermilion::elf_build_id(program_);
    ASSERT_TRUE(id);
    EXPECT_EQ(map->build_id(), id.value());
    EXPECT_GT(map->size(), 1000u);
    EXPECT_EQ(mode_of("self.names"), 0644u);
}

// The check that nm's values in a position-independent program are offsets from its load base:
// a backtrace() of this program, placed in its own maps, is named by its own map.
TEST_F(NameMapScriptTest, NamesAReturnAddressOfThisProgram) {
    const std::optional<NameMap> map = own_map();
    ASSERT_TRUE(map);
    void* frames[8];
    ASSERT_GE(take_backtrace_here(frames, 8), 2);
    // An optimised build may name a copy of the function: "... [clone .constprop.0]".
    const std::string inner = name_of(*map, reinterpret_cast<std::uintptr_t>(frames[0]));
    EXPECT_EQ(inner.rfind("take_backtrace_here(void**, int)", 0), 0u) << inner;
    EXPECT_NE(name_of(*map, reinterpret_cast<std::uintptr_t>(frames[1]))
                  .find("NameMapScriptTest_NamesAReturnAddressOfThisProgram_Test::TestBody()"),
              std::string::npos);
}

TEST_F(NameMapScriptTest, NamesTheFunctionThatCrashedAChild) {
    const std::optional<NameMap> map = own_map();
    ASSERT_TRUE(map);
    for (const auto how : {project_test::CrashHow::NullWrite, project_test::CrashHow::Abort}) {
        const auto child = project_test::crash_child(project_test::CrashPlan{how});
        const auto records = project_test::records_of(child.second);
        ASSERT_FALSE(records.empty());
        const auto& record = records.back(); // the whole one, after the one with no frames
        ASSERT_TRUE(record) << record.error().message;
        std::ostringstream names;
        for (std::uint32_t i = 0; i < record.value().frame_count; ++i) {
            names << name_of(*map, record.value().frames[i]) << "\n";
        }
        const char* crashed = how == project_test::CrashHow::NullWrite ? "crash_by_null_write()\n"
                                                                       : "crash_by_abort()\n";
        EXPECT_NE(names.str().find(crashed), std::string::npos) << names.str();
        EXPECT_NE(names.str().find("project_test::crash_child("), std::string::npos) << names.str();
    }
}

TEST_F(NameMapScriptTest, ShortensANameLongerThanTheGuardReads) {
    // nm stands in: one function whose name is 5000 bytes, a two-byte character across the cut.
    const std::string name = std::string(4092, 'f') + "\xc3\xa9" + std::string(906, 'g');
    make_file("nm",
              "#!/bin/sh\nprintf '%s\\n' '0000000000001000 0000000000000010 T " + name + "'\n");
    ASSERT_EQ(::chmod(at("nm").c_str(), 0755), 0);
    const std::string nm = "NM=" + at("nm");
    const std::string out = at("long.names");
    const gchar* argv[] = {VERMILION_NAME_MAP_SCRIPT, self_.c_str(), out.c_str(), nullptr};
    const gchar* envp[] = {nm.c_str(), "PATH=/usr/bin:/bin", nullptr};
    gint status = -1;
    ASSERT_TRUE(g_spawn_sync(nullptr, const_cast<gchar**>(argv), const_cast<gchar**>(envp),
                             G_SPAWN_STDERR_TO_DEV_NULL, nullptr, nullptr, nullptr, nullptr,
                             &status, nullptr));
    ASSERT_TRUE(WIFEXITED(status) && WEXITSTATUS(status) == 0) << status;
    const auto map = vermilion::read_name_map(out, program_);
    ASSERT_TRUE(map) << map.error().message;
    ASSERT_TRUE(map.value().lookup(0x1000));
    EXPECT_EQ(map.value().lookup(0x1000)->name, std::string(4092, 'f') + "...");
}

TEST_F(NameMapScriptTest, WritesNothingForAProgramWithoutABuildId) {
    make_file("not-elf", "#!/bin/sh\n");
    EXPECT_EQ(run_script(at("not-elf"), at("new.names")), 1);
    EXPECT_FALSE(std::filesystem::exists(at("new.names")));
    make_file("old.names", "kept");
    EXPECT_EQ(run_script(at("not-elf"), at("old.names")), 1);
    EXPECT_EQ(text_of("old.names"), "kept");
    EXPECT_EQ(names_in(""), (std::vector<std::string>{"not-elf", "old.names"}));
}

} // namespace
