// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of find_drive_users(): children the test starts found in the real /proc by what holds the
// test's folder, children of hidden or other accounts only counted, and a /proc built in the
// test's folder for each kind of hold, exactly.

#include "apps/vermilion-guard/drive_users.h"

#include <gtest/gtest.h>
#include <sched.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <cstdio>
#include <filesystem>
#include <map>

#include "test_children.h"

namespace {

using guard_test::ChildPlan;
using guard_test::Hold;
using guard_test::user_of;
using vermilion::DriveUsers;
using vermilion::find_drive_users;

class DriveUsersTest : public guard_test::ChildrenTest {};

TEST_F(DriveUsersTest, FindsTheTestsChildrenByWhatHoldsTheFolder) {
    make_file("open", "text");
    make_file("mapped", "bytes");
    struct Case {
        ChildPlan plan;
        unsigned hold;
    };
    const Case cases[] = {
        {{Hold::Folder, root_, "held (by) me"}, vermilion::kHoldFolder},
        {{Hold::File, at("open")}, vermilion::kHoldFile},
        {{Hold::Map, at("mapped")}, vermilion::kHoldMap},
        {{Hold::Socket, at("socket")}, vermilion::kHoldSocket},
    };
    std::vector<pid_t> pids;
    for (const Case& one : cases) {
        pids.push_back(children_.start(one.plan));
        ASSERT_GT(pids.back(), 0);
    }
    const auto found = find_drive_users(device_, ::getuid());
    ASSERT_TRUE(found) << found.error().message;
    for (std::size_t i = 0; i < pids.size(); ++i) {
        SCOPED_TRACE(i);
        const vermilion::DriveUser* user = user_of(found.value().users, pids[i]);
        ASSERT_NE(user, nullptr);
        if (own_device_) {
            EXPECT_EQ(user->holds, cases[i].hold);
        } else { // the test's working folder or program may hold the device too
            EXPECT_NE(user->holds & cases[i].hold, 0u);
        }
        EXPECT_EQ(user->start_time, vermilion::read_proc_stat("/proc", pids[i])->start_time);
    }
    EXPECT_EQ(user_of(found.value().users, pids[0])->comm, "held (by) me");
    EXPECT_EQ(user_of(found.value().users, ::getpid()), nullptr);
}

TEST_F(DriveUsersTest, FindsAChildWhoseHoldIsOnlyInASecondThread) {
    if (!own_device_) {
        GTEST_SKIP() << "the test's folder shares a file system with its working folder";
    }
    if (::unshare(0) != 0) { // changes nothing: it only asks whether the call is allowed
        GTEST_SKIP() << "unshare() is not allowed here, as in a container";
    }
    make_file("open", "text");
    struct Case {
        ChildPlan plan;
        unsigned hold;
    };
    const Case cases[] = {
        {{Hold::ThreadFolder, root_}, vermilion::kHoldFolder},
        {{Hold::ThreadFile, at("open")}, vermilion::kHoldFile},
        {{Hold::LeaderGone, at("open")}, vermilion::kHoldFile},
    };
    std::vector<pid_t> pids;
    for (const Case& one : cases) {
        pids.push_back(children_.start(one.plan));
        ASSERT_GT(pids.back(), 0);
    }
    const auto found = find_drive_users(device_, ::getuid());
    ASSERT_TRUE(found) << found.error().message;
    for (std::size_t i = 0; i < pids.size(); ++i) {
        SCOPED_TRACE(i);
        const vermilion::DriveUser* user = user_of(found.value().users, pids[i]);
        ASSERT_NE(user, nullptr);
        EXPECT_EQ(user->holds, cases[i].hold);
    }
}

TEST_F(DriveUsersTest, CountsAChildWithDumpingOffAsHidden) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root may look into every process";
    }
    make_file("open", "text");
    ChildPlan plan{Hold::File, at("open")};
    plan.hidden = true;
    const pid_t child = children_.start(plan);
    ASSERT_GT(child, 0);
    const auto found = find_drive_users(device_, ::getuid());
    ASSERT_TRUE(found) << found.error().message;
    EXPECT_EQ(user_of(found.value().users, child), nullptr);
    EXPECT_GE(found.value().hidden, 1);
}

TEST_F(DriveUsersTest, OnlyCountsTheHoldersOfAnotherAccount) {
    make_file("open", "text");
    const pid_t with_file = children_.start({Hold::File, at("open")});
    const pid_t in_folder = children_.start({Hold::Folder, root_});
    ASSERT_GT(with_file, 0);
    ASSERT_GT(in_folder, 0);
    // The children are this test's account's: for any other uid they are another account's.
    const auto found = find_drive_users(device_, ::getuid() + 1);
    ASSERT_TRUE(found) << found.error().message;
    EXPECT_EQ(user_of(found.value().users, with_file), nullptr);
    EXPECT_EQ(user_of(found.value().users, in_folder), nullptr);
    EXPECT_GE(found.value().others, 2);
}

TEST_F(DriveUsersTest, RefusesTheDeviceZero) {
    // Every process has maps of no file, device 0:0: the device 0 would name them all.
    const std::string refused =
        std::string("Could not look at the running programs: ") + vermilion::kNoDeviceReason;
    const auto zero = find_drive_users(0, ::getuid());
    ASSERT_FALSE(zero);
    EXPECT_EQ(zero.error().message, refused);
    const auto among = find_drive_users(std::vector<dev_t>{device_, 0}, ::getuid());
    ASSERT_FALSE(among);
    EXPECT_EQ(among.error().message, refused);
}

TEST_F(DriveUsersTest, AProcRootThatCannotBeListedIsAnError) {
    const auto found = find_drive_users(device_, ::getuid(), at("missing"));
    ASSERT_FALSE(found);
    EXPECT_EQ(found.error().message.rfind("Could not look at the running programs: ", 0), 0u);
}

// A process of the /proc built in the test's folder: its stat line, its links and its maps. A
// link or a maps line "on" is on the test's folder's device; "off" is /proc, another device.
struct FakeProcess {
    std::string pid;
    std::string cwd = "off";
    std::string root = "off";
    std::vector<std::string> fds;
    std::string maps = "off";
    bool has_stat = true;
    unsigned expected = 0; // its holds; 0 when it is not among the users
};

class FakeProcTest : public DriveUsersTest {
protected:
    // The links and maps of a task in the folder `dir` of the test's: "on" leads to the file
    // `held` of the test's folder, "off" to /proc. An empty cwd is left out, and empty maps
    // have no line (an ended main thread's).
    void make_task(const std::string& dir, const std::string& cwd, const std::string& root,
                   const std::vector<std::string>& fds, const std::string& maps) {
        std::filesystem::create_directories(at(dir + "/fd"));
        const auto target = [this](const std::string& where) {
            return where == "on" ? at("held") : std::string("/proc");
        };
        if (!cwd.empty()) {
            std::filesystem::create_symlink(target(cwd), at(dir + "/cwd"));
        }
        std::filesystem::create_symlink(target(root), at(dir + "/root"));
        for (std::size_t i = 0; i < fds.size(); ++i) {
            std::filesystem::create_symlink(target(fds[i]),
                                            at(dir + "/fd/" + std::to_string(i + 3)));
        }
        char device[32];
        std::snprintf(device, sizeof device, "%02x:%02x", major(device_), minor(device_));
        const std::string line = maps == "on" ? device : "00:00";
        make_file(dir + "/maps", maps.empty() ? ""
                                              : "00400000-00401000 r-xp 00000000 00:00 0 [vdso]\n"
                                                "00401000-00402000 r--p 00000000 " +
                                                    line + " 12 /a file\n");
    }
    // PROC/PID with `process`'s files.
    void make_process(const FakeProcess& process) {
        if (process.has_stat) {
            make_file("proc/" + process.pid + "/stat",
                      process.pid + " (comm " + process.pid +
                          ") S 1 1 1 0 -1 0 0 0 0 0 0 0 0 0 20 0 1 0 " + process.pid + "00 0 0\n");
        }
        make_task("proc/" + process.pid, process.cwd, process.root, process.fds, process.maps);
    }
};

TEST_F(FakeProcTest, FindsEachKindOfHoldExactly) {
    make_file("held", "text");
    using vermilion::kHoldFile;
    using vermilion::kHoldFolder;
    using vermilion::kHoldMap;
    using vermilion::kHoldRoot;
    const FakeProcess processes[] = {
        {"101", "on", "off", {}, "off", true, kHoldFolder},
        {"102", "off", "on", {}, "off", true, kHoldRoot},
        {"103", "off", "off", {"off", "on"}, "off", true, kHoldFile},
        {"104", "off", "off", {"off"}, "on", true, kHoldMap},
        {"105", "off", "off", {"off", "off"}, "off", true, 0},
        {"106", "on", "on", {"on"}, "on", true, kHoldFolder | kHoldRoot | kHoldFile | kHoldMap},
        // Its working folder gone, as an ended main thread's: the rest is still looked at.
        {"107", "", "on", {"on"}, "on", true, kHoldRoot | kHoldFile | kHoldMap},
        {"108", "on", "on", {"on"}, "on", false, 0}, // ended before: no stat line
        {std::to_string(::getpid()), "on", "on", {"on"}, "on", true, 0}, // this process
        {"self", "on", "on", {"on"}, "on", true, 0},                     // not a pid
    };
    for (const FakeProcess& process : processes) {
        make_process(process);
    }
    const auto found = find_drive_users(device_, ::getuid(), at("proc"));
    ASSERT_TRUE(found) << found.error().message;
    std::map<pid_t, unsigned> seen;
    for (const vermilion::DriveUser& user : found.value().users) {
        seen[user.pid] = user.holds;
        EXPECT_EQ(user.comm, "comm " + std::to_string(user.pid));
        EXPECT_EQ(user.start_time, static_cast<std::uint64_t>(user.pid) * 100);
    }
    std::map<pid_t, unsigned> expected;
    for (const FakeProcess& process : processes) {
        if (process.expected != 0) {
            expected[std::stoi(process.pid)] = process.expected;
        }
    }
    EXPECT_EQ(seen, expected);
    EXPECT_EQ(found.value().others, 0);
    EXPECT_EQ(found.value().hidden, 0);
}

// A second thread of a process of the /proc built in the test's folder: its main thread holds
// nothing, and its maps are `leader_maps`.
struct FakeThread {
    std::string pid;
    std::string cwd;
    std::string root;
    std::vector<std::string> fds;
    std::string maps;
    std::string leader_maps;
    unsigned expected; // the process's holds
};

TEST_F(FakeProcTest, FindsWhatEachThreadHolds) {
    make_file("held", "text");
    using vermilion::kHoldFile;
    using vermilion::kHoldFolder;
    using vermilion::kHoldMap;
    using vermilion::kHoldRoot;
    const FakeThread threads[] = {
        {"201", "on", "off", {}, "off", "off", kHoldFolder},
        {"202", "off", "on", {}, "off", "off", kHoldRoot},
        {"203", "off", "off", {"off", "on"}, "off", "off", kHoldFile},
        {"204", "off", "off", {}, "on", "", kHoldMap}, // the main thread has ended: no maps
        {"205", "off", "off", {}, "on", "off", 0},     // a thread's memory is the main thread's
        {"206", "off", "off", {"off"}, "off", "", 0},
    };
    std::map<pid_t, unsigned> expected;
    for (const FakeThread& thread : threads) {
        make_process({thread.pid, "off", "off", {}, thread.leader_maps, true, 0});
        // A thread number no process can have (above the kernel's limit of 4194304), so the
        // kernel cannot say whose descriptor table it shares, and its descriptors are looked at.
        make_task("proc/" + thread.pid + "/task/5000" + thread.pid, thread.cwd, thread.root,
                  thread.fds, thread.maps);
        if (thread.expected != 0) {
            expected[std::stoi(thread.pid)] = thread.expected;
        }
    }
    const auto found = find_drive_users(device_, ::getuid(), at("proc"));
    ASSERT_TRUE(found) << found.error().message;
    std::map<pid_t, unsigned> seen;
    for (const vermilion::DriveUser& user : found.value().users) {
        seen[user.pid] = user.holds;
    }
    EXPECT_EQ(seen, expected);
}

// The first block device in /dev; empty when there is none (a container may have none).
std::string a_block_device() {
    std::error_code error;
    for (const auto& entry : std::filesystem::directory_iterator("/dev", error)) {
        if (entry.is_block_file(error)) {
            return entry.path().string();
        }
    }
    return {};
}

TEST_F(FakeProcTest, FindsTheProgramAndTheFileSystemsOwnDevice) {
    make_file("held", "text");
    // 301's program is on the drive; 302's is not; 303's main thread has ended (no maps), and its
    // thread's program is on it.
    make_process({"301", "off", "off", {}, "off", true, 0});
    std::filesystem::create_symlink(at("held"), at("proc/301/exe"));
    make_process({"302", "off", "off", {}, "off", true, 0});
    std::filesystem::create_symlink("/proc", at("proc/302/exe"));
    make_process({"303", "off", "off", {}, "", true, 0});
    make_task("proc/303/task/5000303", "off", "off", {}, "off");
    std::filesystem::create_symlink(at("held"), at("proc/303/task/5000303/exe"));
    const auto programs = find_drive_users(device_, ::getuid(), at("proc"));
    ASSERT_TRUE(programs) << programs.error().message;
    std::map<pid_t, unsigned> seen;
    for (const vermilion::DriveUser& user : programs.value().users) {
        seen[user.pid] = user.holds;
    }
    EXPECT_EQ(seen, (std::map<pid_t, unsigned>{{301, vermilion::kHoldProgram},
                                               {303, vermilion::kHoldProgram}}));

    // 304 has the block device of a file system open: the device itself holds it.
    const std::string block = a_block_device();
    if (block.empty()) {
        GTEST_SKIP() << "no block device in /dev";
    }
    struct stat device {};
    ASSERT_EQ(::stat(block.c_str(), &device), 0);
    make_process({"304", "off", "off", {}, "off", true, 0});
    std::filesystem::create_symlink(block, at("proc/304/fd/3"));
    const auto opened = find_drive_users(device.st_rdev, ::getuid(), at("proc"));
    ASSERT_TRUE(opened) << opened.error().message;
    ASSERT_EQ(opened.value().users.size(), 1u);
    EXPECT_EQ(opened.value().users[0].pid, 304);
    EXPECT_EQ(opened.value().users[0].holds, vermilion::kHoldFile);
}

TEST_F(FakeProcTest, FindsTheHoldersOfAnyOfSeveralDevicesOnce) {
    make_file("held", "text");
    struct stat proc {};
    ASSERT_EQ(::stat("/proc", &proc), 0);
    make_process({"101", "on", "off", {"on"}, "off", true, 0});
    make_process({"102", "off", "off", {}, "off", true, 0});
    const auto pids_for = [&](const std::vector<dev_t>& devices) {
        const auto found = vermilion::find_drive_users(devices, ::getuid(), at("proc"));
        EXPECT_TRUE(found) << found.error().message;
        std::map<pid_t, unsigned> seen;
        for (const vermilion::DriveUser& user :
             found ? found.value().users : std::vector<vermilion::DriveUser>()) {
            seen[user.pid] = user.holds;
        }
        return seen;
    };
    using vermilion::kHoldFile;
    using vermilion::kHoldFolder;
    using vermilion::kHoldRoot;
    EXPECT_EQ(pids_for({makedev(0, 4095), device_}),
              (std::map<pid_t, unsigned>{{101, kHoldFolder | kHoldFile}}));
    EXPECT_EQ(pids_for({device_, proc.st_dev}),
              (std::map<pid_t, unsigned>{{101, kHoldFolder | kHoldRoot | kHoldFile},
                                         {102, kHoldFolder | kHoldRoot}}));
    EXPECT_TRUE(pids_for({}).empty());
}

} // namespace
