// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of what the guard reads at an IDE's registration: the executable's kind, the program in
// its maps, its name map by its build ID, and its start, with this test program as the IDE.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <cinttypes>
#include <cstdio>

#include "apps/vermilion-guard/ide_facts.h"
#include "project/elf_build_id.h"
#include "project/guard_protocol.h"
#include "trace_fixture.h"

namespace guard_test {
namespace {

using vermilion::GuardFd;

TEST(IdeFactsTest, AnExecutableMustBeARegularFile) {
    const GuardFd exe(::open("/proc/self/exe", O_RDONLY | O_CLOEXEC));
    const GuardFd folder(::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    int ends[2] = {-1, -1};
    ASSERT_EQ(::pipe2(ends, O_CLOEXEC), 0);
    const GuardFd read_end(ends[0]);
    const GuardFd write_end(ends[1]);
    EXPECT_TRUE(vermilion::is_regular_file(exe.get()));
    EXPECT_FALSE(vermilion::is_regular_file(folder.get()));
    EXPECT_FALSE(vermilion::is_regular_file(read_end.get()));
    EXPECT_FALSE(vermilion::is_regular_file(-1));
}

TEST(IdeFactsTest, LooksForTheNameMapBesideTheProgramThenWhereAnInstallPutsIt) {
    EXPECT_EQ(vermilion::name_map_places("/usr/bin/vermilion-ide"),
              (std::vector<std::string>{"/usr/bin/vermilion-ide.names",
                                        "/usr/bin/../share/vermilion/vermilion-ide.names"}));
    EXPECT_TRUE(vermilion::name_map_places("").empty());
    EXPECT_TRUE(vermilion::name_map_places("/usr/bin/").empty());
}

TEST(IdeFactsTest, ReadsItsOwnProgramAndStartFromItsMaps) {
    g_autofree char* maps = nullptr;
    ASSERT_TRUE(g_file_get_contents("/proc/self/maps", &maps, nullptr, nullptr));
    g_autofree char* path = g_file_read_link("/proc/self/exe", nullptr);
    const GuardFd exe(::open("/proc/self/exe", O_RDONLY | O_CLOEXEC));
    const std::int64_t now = g_get_real_time();
    const vermilion::IdeFacts facts = vermilion::read_ide_facts(exe.get(), maps, ::getpid());
    EXPECT_FALSE(facts.maps.empty());
    EXPECT_EQ(facts.program, path);
    EXPECT_EQ(facts.names, nullptr); // no map beside the test program
    EXPECT_GT(facts.started_us, now - std::int64_t{24} * 3600 * 1000000);
    EXPECT_LE(facts.started_us, now);
    // Maps it refuses leave everything but the start empty.
    const vermilion::IdeFacts refused =
        vermilion::read_ide_facts(exe.get(), "nonsense", ::getpid());
    EXPECT_TRUE(refused.maps.empty());
    EXPECT_TRUE(refused.program.empty());
}

class IdeNameMapTest : public TraceTest {};

TEST_F(IdeNameMapTest, TakesTheMapWhoseBuildIdIsTheExecutables) {
    // The maps name this program's file (by its device and inode) at a path in the test's folder,
    // where a map of its build is.
    const GuardFd exe(::open("/proc/self/exe", O_RDONLY | O_CLOEXEC));
    struct stat info {};
    ASSERT_EQ(::fstat(exe.get(), &info), 0);
    const vermilion::Result<std::string> build_id = vermilion::elf_build_id(exe.get());
    ASSERT_TRUE(build_id) << build_id.error().message;
    char line[256];
    std::snprintf(line, sizeof line, "55d0c0000000-55d0c0001000 r--p 00000000 %02x:%02x %ju %s\n",
                  major(info.st_dev), minor(info.st_dev), static_cast<std::uintmax_t>(info.st_ino),
                  at("ide").c_str());
    make_file("ide.names", "vermilion-names 1 " + build_id.value() + "\n1000 20 main\n");
    const vermilion::IdeFacts facts = vermilion::read_ide_facts(exe.get(), line, ::getpid());
    EXPECT_EQ(facts.program, at("ide"));
    ASSERT_NE(facts.names, nullptr);
    EXPECT_EQ(facts.names->size(), 1u);
    // A map of another build is not taken.
    make_file("ide.names", "vermilion-names 1 00ff\n1000 20 main\n");
    EXPECT_EQ(vermilion::read_ide_facts(exe.get(), line, ::getpid()).names, nullptr);
}

} // namespace
} // namespace guard_test
