// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for encrypted_place and the place in look_at_path, in the command line's files and in
// --diff, on a fake /sys made in the test's folder as the kernel shows a container that udisks
// opened (a device-mapper device on a loop device), and a fake mount table.

#include <gtest/gtest.h>

#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/diff_arguments.h"
#include "core/encrypted_place.h"
#include "core/open_arguments.h"
#include "look_at_all.h"
#include "open_test_dir.h"

namespace {

namespace fs = std::filesystem;
using vermilion::encrypted_place;
using vermilion::EncryptedPlace;
using vermilion::PathKind;
using Place = std::optional<EncryptedPlace>;

// What the kernel shows of a container opened by udisks (cryptsetup's dm UUID: "CRYPT-LUKS2-",
// the LUKS UUID without dashes, "-", the device's name), and the place it gives.
constexpr const char* kDmUuid =
    "CRYPT-LUKS2-0f3a7c1e5b2d4e8f9a6c1d2e3f405162-luks-0f3a7c1e-5b2d-4e8f-9a6c-1d2e3f405162\n";
constexpr const char* kBacking = "/home/tester/0f3a7c1e.madder\n";
const EncryptedPlace kPlace{"/home/tester/0f3a7c1e.madder", "0f3a7c1e"};

// A device as /sys shows it: dm/uuid (none: no dm/ folder, as for a disk), the devices it rests on
// (slaves/), and the backing_file of each of them that is a loop device (none: no such file).
struct Device {
    const char* dm_uuid = kDmUuid;
    std::vector<std::string> slaves{"loop0"};
    const char* backing = kBacking;
};

Device with_uuid(const char* dm_uuid) {
    Device device;
    device.dm_uuid = dm_uuid;
    return device;
}

Device with_slaves(std::vector<std::string> slaves) {
    Device device;
    device.slaves = std::move(slaves);
    return device;
}

Device with_backing(const char* backing) {
    Device device;
    device.backing = backing;
    return device;
}

vermilion::OpenRequest request_of(const std::vector<vermilion::ArgumentFile>& arguments,
                                  const vermilion::KernelView& kernel) {
    return vermilion::make_open_request(arguments, look_at_all(arguments, kernel));
}

vermilion::DiffFiles files_of(const std::vector<vermilion::ArgumentFile>& arguments,
                              const vermilion::KernelView& kernel) {
    return vermilion::make_diff_files(arguments, look_at_all(arguments, kernel));
}

// The test's folder, with a fake /sys in its folder "sys", laid out as the kernel's: links from
// dev/block/MAJ:MIN, block/loopN and slaves/ to the devices' folders.
class FakeSys : public open_test::OpenTestDir {
protected:
    std::string sys() const { return path_of("sys"); }
    // The fake /sys, and the mount table in the file "mountinfo" (none unless a test writes it).
    vermilion::KernelView kernel() const { return {sys(), path_of("mountinfo")}; }

    // Shows the block device `name`: its folder, linked from block/ and, when `numbers` ("7:1")
    // are given, from dev/block/; its dm/uuid (none: no dm/ folder); the devices it rests on
    // (slaves/, links to their folders, which the test shows too).
    void show_block(const std::string& name, const char* dm_uuid,
                    const std::vector<std::string>& slaves, const std::string& numbers = "") {
        const fs::path folder = root_ / "sys/devices/virtual/block" / name;
        fs::create_directories(folder / "slaves");
        fs::create_directories(root_ / "sys/dev/block");
        fs::create_directories(root_ / "sys/block");
        fs::create_directory_symlink("../devices/virtual/block/" + name,
                                     root_ / "sys/block" / name);
        if (!numbers.empty()) {
            fs::create_directory_symlink("../../devices/virtual/block/" + name,
                                         root_ / "sys/dev/block" / numbers);
            std::ofstream(folder / "dev") << numbers << "\n";
        }
        if (dm_uuid != nullptr) {
            fs::create_directories(folder / "dm");
            std::ofstream(folder / "dm/uuid") << dm_uuid;
        }
        for (const std::string& slave : slaves) {
            fs::create_directory_symlink("../../" + slave, folder / "slaves" / slave);
        }
    }

    // Shows the loop device `name` (see show_block), its file `backing` (none: no such file).
    void show_loop(const std::string& name, const char* backing, const std::string& numbers = "") {
        show_block(name, nullptr, {}, numbers);
        const fs::path loop = root_ / "sys/devices/virtual/block" / name / "loop";
        fs::create_directories(loop);
        if (backing != nullptr) {
            std::ofstream(loop / "backing_file") << backing;
        }
    }

    // Shows `device` as dm-0 with the numbers `dev_major`:`dev_minor`; a device below it whose
    // name begins with "loop" as a loop device.
    void show(unsigned int dev_major, unsigned int dev_minor, const Device& device) {
        show_block("dm-0", device.dm_uuid, device.slaves,
                   std::to_string(dev_major) + ":" + std::to_string(dev_minor));
        for (const std::string& slave : device.slaves) {
            if (slave.compare(0, 4, "loop") == 0) {
                show_loop(slave, device.backing);
            } else {
                show_block(slave, nullptr, {});
            }
        }
    }

    // The numbers of a fake container's device: 252:0, or 252:1 when the disk the test's folder
    // lies on has 252:0 itself (as on GitHub's Ubuntu 24.04 runner), since every file on that disk
    // would otherwise lie on the container.
    std::pair<unsigned int, unsigned int> container_numbers() const {
        struct stat st;
        if (::stat(root_.c_str(), &st) == 0 && major(st.st_dev) == 252 && minor(st.st_dev) == 0) {
            return {252, 1};
        }
        return {252, 0};
    }

    // Shows `device` with the numbers of the device that `path` is on.
    void show_device_of(const std::string& path, const Device& device) {
        struct stat st;
        ASSERT_EQ(::stat(path.c_str(), &st), 0) << path;
        show(major(st.st_dev), minor(st.st_dev), device);
    }
};

struct Case {
    const char* what;
    Device device;
    Place expected;
};

const Case kCases[] = {
    {"an opened container", Device{}, kPlace},
    {"its file deleted", with_backing("/home/tester/0f3a7c1e.madder (deleted)\n"), kPlace},
    {"its file renamed: the digits are the UUID's",
     Device{"CRYPT-LUKS2-a1b2c3d4e5f60718293a4b5c6d7e8f90-luks-x\n",
            {"loop0"},
            "/home/tester/0f3a7c1e.madder\n"},
     EncryptedPlace{"/home/tester/0f3a7c1e.madder", "a1b2c3d4"}},
    {"no line feed", with_backing("/home/tester/0f3a7c1e.madder"), kPlace},
    {"a disk", with_uuid(nullptr), std::nullopt},
    {"LVM", with_uuid("LVM-Xc1fJ0sBq2zXc1fJ0sBq2zXc1fJ0sBq2zXc1fJ0sBq2zXc1fJ0sBq2z\n"),
     std::nullopt},
    {"LUKS1", with_uuid("CRYPT-LUKS1-0f3a7c1e5b2d4e8f9a6c1d2e3f405162-luks-x\n"), std::nullopt},
    {"plain dm-crypt", with_uuid("CRYPT-PLAIN-luks-x\n"), std::nullopt},
    {"capital digits", with_uuid("CRYPT-LUKS2-0F3A7C1E5B2D4E8F9A6C1D2E3F405162-luks-x\n"), kPlace},
    {"a UUID cut short", with_uuid("CRYPT-LUKS2-0f3a"), std::nullopt},
    {"nothing below", with_slaves({}), std::nullopt},
    {"two loop devices below", with_slaves({"loop0", "loop1"}), std::nullopt},
    {"a USB stick below", with_slaves({"sdb1"}), std::nullopt},
    {"LVM below (dm-12)", with_slaves({"dm-12"}), std::nullopt},
    {"a loop device's partition below", with_slaves({"loop0p1"}), std::nullopt},
    {"a loop device without a number", with_slaves({"loop"}), std::nullopt},
    // Its file cannot be read: it may be a project. Not mounted at its digits, an image with
    // another name is not one (LB-42).
    {"no backing file", with_backing(nullptr), EncryptedPlace{"", "0f3a7c1e"}},
    {"someone's own image", with_backing("/home/tester/acme.img\n"), std::nullopt},
    {".madder then more", with_backing("/home/tester/0f3a7c1e.madder.bak (deleted)\n"),
     std::nullopt},
};

class EncryptedDevice : public FakeSys, public ::testing::WithParamInterface<Case> {};

// A loop device below is judged by its file, which lies on a disk here (8:1, not shown).
TEST_P(EncryptedDevice, IsInsideWhenItIsAProjectOnALoopDevice) {
    show(252, 0, GetParam().device);
    std::ofstream(root_ / "mountinfo") << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n";
    EXPECT_EQ(encrypted_place(252, 0, kernel()), GetParam().expected) << GetParam().what;
    EXPECT_EQ(encrypted_place(252, 1, kernel()), std::nullopt) << GetParam().what;
}

INSTANTIATE_TEST_SUITE_P(Each, EncryptedDevice, ::testing::ValuesIn(kCases));

TEST_F(FakeSys, APathIsJudgedByTheDeviceItIsOnOrItsNearestFolder) {
    const std::string file = make_file("a.txt");
    show_device_of(root_.string(), Device{});
    EXPECT_EQ(encrypted_place(file, kernel()), kPlace);
    EXPECT_EQ(encrypted_place(root_.string(), kernel()), kPlace);
    EXPECT_EQ(encrypted_place(path_of("new/deeper/b.txt"), kernel()), kPlace);
    EXPECT_EQ(encrypted_place(file + "/below", kernel()), kPlace);
    fs::create_symlink("loop", root_ / "loop");
    EXPECT_EQ(encrypted_place(path_of("loop"), kernel()), std::nullopt); // another failure
    EXPECT_EQ(encrypted_place(file), std::nullopt); // the real /sys: the folder is in no project
}

// /proc is a device of its own, shown here as a container; the test's folder is not shown.
TEST_F(FakeSys, ALinkIsFollowedToWhereItLeads) {
    show_device_of("/proc", Device{});
    fs::create_directory_symlink("/proc", root_ / "link");
    EXPECT_EQ(encrypted_place(path_of("link"), kernel()), kPlace);
    EXPECT_EQ(encrypted_place(path_of("link/nothing-here/b.txt"), kernel()), kPlace);
    EXPECT_EQ(encrypted_place(make_file("a.txt"), kernel()), std::nullopt);
}

TEST_F(FakeSys, ALookGivesThePlace) {
    show_device_of(root_.string(), Device{});
    std::ofstream(root_ / "a.txt") << "12345";
    const vermilion::PathLook file = vermilion::look_at_path_in(path_of("a.txt"), kernel());
    EXPECT_EQ(file.kind, PathKind::File);
    EXPECT_EQ(file.size, std::optional<std::uint64_t>(5));
    EXPECT_EQ(file.place, kPlace);
    EXPECT_EQ(vermilion::look_at_path_in(make_dir("sub"), kernel()).place, kPlace);
    const vermilion::PathLook missing = vermilion::look_at_path_in(path_of("new/b.txt"), kernel());
    EXPECT_EQ(missing.kind, PathKind::Missing);
    EXPECT_EQ(missing.place, kPlace);
    fs::create_symlink("loop", root_ / "loop");
    EXPECT_EQ(vermilion::look_at_path_in(path_of("loop"), kernel()).place, std::nullopt);
    EXPECT_EQ(vermilion::look_at_path(path_of("a.txt")).place, std::nullopt);
}

// A link inside the project that leads out of it is a name inside it: the folder that holds it is.
TEST_F(FakeSys, ALookAtALinkLeadingOutGivesThePlaceOfItsFolder) {
    show_device_of(root_.string(), Device{});
    fs::create_symlink("/proc/version", root_ / "out");
    const vermilion::PathLook look = vermilion::look_at_path_in(path_of("out"), kernel());
    EXPECT_EQ(look.kind, PathKind::File);
    EXPECT_EQ(look.place, kPlace);
    EXPECT_EQ(vermilion::look_at_path_in("/proc/version", kernel()).place, std::nullopt);
}

// /proc is shown as the project, reached through a link; the test's folder is outside it.
TEST_F(FakeSys, AMissingFileInsideAProjectIsOpenedNotAskedAbout) {
    show_device_of("/proc", Device{});
    fs::create_directory_symlink("/proc", root_ / "project");
    const std::string inside = path_of("project/no-such-folder/new.txt");
    const std::string outside = path_of("new.txt");
    const vermilion::OpenRequest request = request_of({{"in", inside}, {"out", outside}}, kernel());
    EXPECT_EQ(request.paths, std::vector<std::string>{inside});
    ASSERT_EQ(request.missing.size(), 1u);
    EXPECT_EQ(request.missing[0].path, outside);
}

// The project is mounted at T/my project (its device shown as the container), a folder here on the
// test's own disk: a name below it is inside by its text, wherever a link leads.
TEST_F(FakeSys, ANameBelowAProjectsMountPointIsInsideWhateverItLeadsTo) {
    const auto [dev_major, dev_minor] = container_numbers();
    show(dev_major, dev_minor, Device{});
    const std::string point = make_dir("my project");
    std::ofstream(root_ / "mountinfo")
        << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 " << dev_major << ":" << dev_minor << " / "
        << path_of("my\\040project") << " rw - ext4 /dev/dm-0 rw\n";
    fs::create_directory_symlink("/proc", point + "/out");
    fs::create_symlink("loop", point + "/loop");
    make_file("a.txt");
    const std::pair<std::string, Place> cases[] = {
        {point, kPlace},
        {point + "/out/version", kPlace},          // a link above that leads out
        {point + "/out/new.txt", kPlace},          // missing, past that link
        {point + "/loop", kPlace},                 // stat() fails with ELOOP
        {point + "/../a.txt", std::nullopt},       // read as text: not below it
        {"/" + point + "/out/new.txt", kPlace},    // a leading "//" (pass 3, P-1)
        {"//" + point + "/out/new.txt", kPlace},   // three
        {"/" + point + "/./out//version", kPlace}, // "/./" and "//" inside
        {"/" + point + "/", kPlace},               // a trailing "/"
        {path_of("my projectile/b.txt"), std::nullopt},
    };
    for (const auto& [path, place] : cases) {
        EXPECT_EQ(vermilion::encrypted_place_by_name(path, kernel()), place) << path;
        EXPECT_EQ(vermilion::look_at_path_in(path, kernel()).place, place) << path;
    }
    EXPECT_EQ(vermilion::look_at_path_in(point + "/loop", kernel()).kind, PathKind::File);
    const vermilion::OpenRequest request =
        request_of({{"new.txt", point + "/out/new.txt"}}, kernel());
    EXPECT_EQ(request.paths, std::vector<std::string>{point + "/out/new.txt"});
    EXPECT_TRUE(request.missing.empty());
    std::ofstream(root_ / "mountinfo", std::ios::app) << "not a line of the kernel's\n";
    EXPECT_EQ(vermilion::encrypted_place_by_name(point, kernel()), std::nullopt);
}

// Other names of the same files (pass 3, P-1): the kernel's links in /proc and /dev/fd, and a
// person's own link to the mount point, lead into the project without its mount point's text.
TEST_F(FakeSys, ANameThatLeadsIntoAProjectThroughLinksIsInside) {
    const auto [dev_major, dev_minor] = container_numbers();
    show(dev_major, dev_minor, Device{});
    const std::string point = make_dir("my project");
    std::ofstream(root_ / "mountinfo")
        << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 " << dev_major << ":" << dev_minor << " / "
        << path_of("my\\040project") << " rw - ext4 /dev/dm-0 rw\n";
    const std::string away = make_dir("away");
    fs::create_directory_symlink(away, point + "/out");
    fs::create_directory_symlink(point, path_of("mine"));
    fs::create_directory_symlink(path_of("mine") + "/out", path_of("via"));
    fs::create_directory_symlink("l2", path_of("l1"));
    fs::create_directory_symlink("l1", path_of("l2"));
    fs::create_directory_symlink(away, path_of("elsewhere"));
    const std::string gone = make_file("my project/gone.txt");
    const int folder = ::open(point.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    const int file = ::open(gone.c_str(), O_RDONLY | O_CLOEXEC);
    int pipe_ends[2];
    ASSERT_EQ(::pipe(pipe_ends), 0);
    ASSERT_GE(folder, 0);
    ASSERT_GE(file, 0);
    ASSERT_EQ(::unlink(gone.c_str()), 0);
    const std::string fd = "/proc/self/fd/" + std::to_string(folder);
    const std::pair<std::string, Place> cases[] = {
        {"/proc/self/root" + point + "/out/new.txt", kPlace},
        {"/proc/thread-self/root" + point + "/out/new.txt", kPlace},
        {"/proc/" + std::to_string(::getpid()) + "/root" + point + "/out/new.txt", kPlace},
        {fd + "/out/new.txt", kPlace},
        {"/dev/fd/" + std::to_string(folder) + "/out/a.txt", kPlace},
        {"/proc/self/fd/" + std::to_string(file), kPlace}, // " (deleted)"
        {path_of("mine/out/new.txt"), kPlace},
        {path_of("mine/new.txt"), kPlace},
        {path_of("mine"), kPlace},
        {path_of("via/new.txt"), kPlace}, // through the project, then out
        {path_of("mine/../a.txt"), std::nullopt},
        {path_of("mine/out/../../a.txt"), kPlace}, // it reads the project's link "out" on the way
        {path_of("l1/a.txt"), std::nullopt},       // a loop of links ends the walk
        {"/proc/self/fd/" + std::to_string(pipe_ends[0]), std::nullopt},
        {path_of("elsewhere/new.txt"), std::nullopt},
        {"/proc/self/root" + away + "/new.txt", std::nullopt},
        {"/proc/self/root" + path_of("my projectile/b.txt"), std::nullopt},
    };
    for (const auto& [path, place] : cases) {
        EXPECT_EQ(vermilion::encrypted_place_by_name(path, kernel()), place) << path;
        EXPECT_EQ(vermilion::look_at_path_in(path, kernel()).place, place) << path;
        EXPECT_EQ(encrypted_place(path, kernel()), place) << path;
    }
    const std::string cwd = fs::current_path();
    fs::current_path(root_);
    EXPECT_EQ(vermilion::encrypted_place_by_name("/proc/self/cwd/my project/out/new.txt", kernel()),
              kPlace);
    EXPECT_EQ(vermilion::encrypted_place_by_name("/proc/self/cwd/away/new.txt", kernel()),
              std::nullopt);
    fs::current_path(cwd);
    const vermilion::OpenRequest request =
        request_of({{"new.txt", "/proc/self/root" + point + "/out/new.txt"}}, kernel());
    EXPECT_TRUE(request.missing.empty());
    ::close(folder);
    ::close(file);
    ::close(pipe_ends[0]);
    ::close(pipe_ends[1]);
}

// Disk images kept in the project (mounted at T/project from 252:0, shown as its container), then
// attached as loop devices and mounted: their files are the project's bytes (pass 3, P-2). The
// mount table says where each loop device's file lies; T/a.img lies on a disk (8:1).
TEST_F(FakeSys, AFileOnADiskImageKeptInAProjectIsInside) {
    show(252, 0, Device{});
    const std::string project = path_of("project");
    std::ofstream(root_ / "mountinfo") << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 252:0 / "
                                       << project << " rw - ext4 /dev/dm-0 rw\n61 29 7:1 / "
                                       << path_of("image") << " rw - ext4 /dev/loop1 rw\n";
    show_loop("loop1", (project + "/inner.img\n").c_str(), "7:1");
    // An image inside that image, its file since deleted.
    show_loop("loop2", (path_of("image/deeper.img") + " (deleted)\n").c_str(), "7:2");
    // LVM inside a LUKS1 image in the project; LVM over a disk and an image in the project.
    show_loop("loop3", (project + "/luks1.img\n").c_str());
    show_block("dm-1", "CRYPT-LUKS1-0f3a7c1e5b2d4e8f9a6c1d2e3f405162-x\n", {"loop3"});
    show_block("dm-2", "LVM-Xc1fJ0sBq2z\n", {"dm-1"}, "252:2");
    show_block("sdb1", nullptr, {});
    show_block("dm-3", "LVM-Yc1fJ0sBq2z\n", {"sdb1", "loop1"}, "252:3");
    // Outside: an image on the disk, and LVM on it; inside: a loop device whose file is unknown.
    show_loop("loop4", (path_of("a.img") + "\n").c_str(), "7:4");
    show_block("dm-4", "LVM-Zc1fJ0sBq2z\n", {"loop4"}, "252:4");
    show_loop("loop5", nullptr, "7:5");
    const std::pair<std::pair<unsigned int, unsigned int>, Place> cases[] = {
        {{7, 1}, kPlace},           {{7, 2}, kPlace},       {{252, 2}, kPlace},
        {{252, 3}, kPlace},         {{7, 4}, std::nullopt}, {{252, 4}, std::nullopt},
        {{7, 5}, EncryptedPlace{}},
    };
    for (const auto& [numbers, place] : cases) {
        EXPECT_EQ(encrypted_place(numbers.first, numbers.second, kernel()), place)
            << numbers.first << ":" << numbers.second;
    }
    const std::string notes = path_of("image/notes.txt");
    EXPECT_EQ(encrypted_place(notes, kernel()), kPlace);
    EXPECT_EQ(vermilion::look_at_path_in(notes, kernel()).place, kPlace);
}

// A LUKS2 container that Vermilion did not make is an ordinary place, whatever tool opened it
// (LB-42): a home kept by systemd-homed, and an image the Disks app opened. A project kept in such
// a home is still one.
TEST_F(FakeSys, AContainerThatIsNotVermilionsIsAnOrdinaryPlace) {
    const std::string home = make_dir("home");
    const std::string image = make_dir("Private");
    const std::string project = make_dir("0f3a7c1e");
    show_block("dm-1", "CRYPT-LUKS2-1a2b3c4d5b2d4e8f9a6c1d2e3f405162-home-tester\n", {"loop1"},
               "252:101");
    show_loop("loop1", "/home/tester.home\n");
    show_block("dm-2", "CRYPT-LUKS2-2b3c4d5e5b2d4e8f9a6c1d2e3f405162-luks-x\n", {"loop2"},
               "252:102");
    show_loop("loop2", (home + "/private.img\n").c_str());
    show_block("dm-3", kDmUuid, {"loop3"}, "252:103");
    show_loop("loop3", (home + "/0f3a7c1e.madder\n").c_str());
    std::ofstream(root_ / "mountinfo")
        << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 252:101 / " << home
        << " rw - ext4 /dev/dm-1 rw\n61 29 252:102 / " << image
        << " rw - ext4 /dev/dm-2 rw\n62 29 252:103 / " << project << " rw - ext4 /dev/dm-3 rw\n";
    for (const std::string& folder : {home, image}) {
        EXPECT_EQ(encrypted_place(folder + "/a.txt", kernel()), std::nullopt) << folder;
        EXPECT_EQ(vermilion::encrypted_place_by_name(folder, kernel()), std::nullopt) << folder;
        EXPECT_EQ(vermilion::look_at_path_in(folder + "/a.txt", kernel()).place, std::nullopt);
    }
    EXPECT_EQ(encrypted_place(252, 101, kernel()), std::nullopt);
    EXPECT_EQ(encrypted_place(252, 102, kernel()), std::nullopt);
    EXPECT_EQ(encrypted_place(home + "/0f3a7c1e.madder", kernel()), std::nullopt);
    EXPECT_EQ(encrypted_place(project + "/a.txt", kernel()),
              (EncryptedPlace{home + "/0f3a7c1e.madder", "0f3a7c1e"}));
    const vermilion::OpenRequest request = request_of({{"new.txt", home + "/new.txt"}}, kernel());
    EXPECT_EQ(request.missing.size(), 1u); // asked about, as anywhere
}

// A project whose file no longer has a project's name (renamed while it is open, or attached again
// under its new name) is known by where udisks mounts it: a folder named by its digits, or by them
// and a number when that name was taken (LB-42; review 2, finding 1).
TEST_F(FakeSys, ARenamedProjectIsKnownByTheFolderItIsMountedAt) {
    show(252, 100, with_backing("/home/tester/a.img\n"));
    const EncryptedPlace renamed{"/home/tester/a.img", "0f3a7c1e"};
    const std::pair<std::string, Place> cases[] = {
        {"0f3a7c1e", renamed},       {"0f3a7c1e1", renamed},        {"0f3a7c1e12", renamed},
        {"0f3a7c1ex", std::nullopt}, {"0f3a7c1", std::nullopt},     {"x0f3a7c1e", std::nullopt},
        {"1a2b3c4d", std::nullopt},  {"0f3a7c1e/sub", std::nullopt}};
    for (const auto& [folder, place] : cases) {
        const std::string point = path_of("media/" + folder);
        std::ofstream(root_ / "mountinfo")
            << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 252:100 / " << point
            << " rw - ext4 /dev/dm-0 rw\n";
        EXPECT_EQ(encrypted_place(252, 100, kernel()), place) << folder;
        EXPECT_EQ(vermilion::encrypted_place_by_name(point + "/a.txt", kernel()), place) << folder;
    }
    EXPECT_TRUE(renamed.is_project());
    // Another device mounted at those digits says nothing of this one.
    std::ofstream(root_ / "mountinfo") << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 8:2 / "
                                       << path_of("media/0f3a7c1e") << " rw - ext4 /dev/sda2 rw\n";
    EXPECT_EQ(encrypted_place(252, 100, kernel()), std::nullopt);
    // Without the mount table it cannot be told: inside, with no file, so not known as a project.
    fs::remove(root_ / "mountinfo");
    EXPECT_EQ(encrypted_place(252, 100, kernel()), (EncryptedPlace{"", "0f3a7c1e"}));
    EXPECT_FALSE((EncryptedPlace{"", "0f3a7c1e"}).is_project());
}

// Someone's own LUKS2 image kept inside an open project holds the project's bytes: inside it.
TEST_F(FakeSys, AnImageOfSomeonesOwnKeptInAProjectIsInsideTheProject) {
    show(252, 100, Device{});
    const std::string project = path_of("0f3a7c1e");
    show_block("dm-1", "CRYPT-LUKS2-1a2b3c4d5b2d4e8f9a6c1d2e3f405162-luks-x\n", {"loop1"},
               "252:101");
    show_loop("loop1", (project + "/own.img\n").c_str());
    std::ofstream(root_ / "mountinfo") << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n60 29 252:100 / "
                                       << project << " rw - ext4 /dev/dm-0 rw\n61 29 252:101 / "
                                       << path_of("Private") << " rw - ext4 /dev/dm-1 rw\n";
    EXPECT_EQ(encrypted_place(252, 101, kernel()), kPlace);
    EXPECT_EQ(vermilion::encrypted_place_by_name(path_of("Private/a.txt"), kernel()), kPlace);
}

// Images kept one inside another, loopK's file in loop(K-1)'s mount, loop1's on the disk: eight
// steps reach the disk from loop8; from loop9 they run out, and that counts as inside.
TEST_F(FakeSys, AChainOfDevicesTooLongToFollowCountsAsInside) {
    std::ofstream table(root_ / "mountinfo");
    table << "29 1 8:1 / / rw - ext4 /dev/sda1 rw\n";
    for (int k = 1; k <= 9; ++k) {
        const std::string image = path_of("image" + std::to_string(k));
        const std::string file =
            k == 1 ? path_of("a.img") : path_of("image" + std::to_string(k - 1)) + "/b.img";
        show_loop("loop" + std::to_string(k), (file + "\n").c_str(), "7:" + std::to_string(k));
        table << 60 + k << " 29 7:" << k << " / " << image << " rw - ext4 /dev/loop" << k
              << " rw\n";
    }
    table.close();
    EXPECT_EQ(encrypted_place(7, 8, kernel()), std::nullopt);
    EXPECT_EQ(encrypted_place(7, 9, kernel()), EncryptedPlace{});
}

// Without a mount table, a loop device's file is judged by stat(): here it lies in the test's
// folder, whose device is shown as the project's container.
TEST_F(FakeSys, ALoopDevicesFileIsJudgedByStatWithoutTheMountTable) {
    show_device_of(root_.string(), Device{});
    struct stat st;
    ASSERT_EQ(::stat(root_.c_str(), &st), 0);
    const unsigned int minor_number = major(st.st_dev) == 7 && minor(st.st_dev) == 1 ? 2 : 1;
    show_loop("loop1", (path_of("inner.img") + "\n").c_str(), "7:" + std::to_string(minor_number));
    EXPECT_EQ(encrypted_place(7, minor_number, kernel()), kPlace);
}

TEST_F(FakeSys, DiffRefusesAFileInsideAProject) {
    show_device_of("/proc", Device{});
    fs::create_directory_symlink("/proc", root_ / "project");
    const std::string outside = make_file("a.txt");
    const vermilion::DiffFiles inside =
        files_of({{"a.txt", outside}, {"project/version", path_of("project/version")}}, kernel());
    EXPECT_EQ(inside.messages,
              std::vector<std::string>{"project/version is in the encrypted project 0f3a7c1e"});
    EXPECT_TRUE(inside.left.path.empty());
    const vermilion::DiffFiles missing =
        files_of({{"a.txt", outside}, {"gone", path_of("project/gone")}}, kernel());
    EXPECT_EQ(missing.messages,
              std::vector<std::string>{"gone is in the encrypted project 0f3a7c1e"});
    EXPECT_TRUE(files_of({{"a.txt", outside}, {"a.txt", outside}}, kernel()).messages.empty());
}

} // namespace
