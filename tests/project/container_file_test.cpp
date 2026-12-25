// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the container file: made of random bytes and removed on Cancel or failure, never
// through a link, opened only as its owner's, grown and cut back, and only on a local disk.

#include "project/container_file.h"

#include <fcntl.h>
#include <glib.h>
#include <linux/magic.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "project/folder_read.h"
#include "project/luks_header.h"
#include "project_test_util.h"

namespace {

using vermilion::ContainerFile;
using vermilion::kContainerLeastBytes;

constexpr std::uint64_t kMiB = 1048576;
constexpr std::uint64_t kLeast = kContainerLeastBytes;
const std::string kName = "0f3a7c1e.madder";
const std::string kPart = ".0f3a7c1e.madder.part"; // its name until give_name()

// File systems as statfs() and the mount table name them: a local disk, network shares, and a 9p
// share whose server passes its host's ext4 type on to statfs().
using Answer = vermilion::Result<vermilion::FileSystemType>;
constexpr vermilion::FileSystemCall ext4 = [](int) {
    return Answer::ok({EXT4_SUPER_MAGIC, "ext4"});
};
constexpr vermilion::FileSystemCall nfs = [](int) { return Answer::ok({NFS_SUPER_MAGIC, "nfs4"}); };
constexpr vermilion::FileSystemCall fuse = [](int) {
    return Answer::ok({FUSE_SUPER_MAGIC, "fuse.sshfs"});
};
constexpr vermilion::FileSystemCall nine_p = [](int) {
    return Answer::ok({EXT4_SUPER_MAGIC, "9p"});
};

using Reports = std::vector<std::pair<std::uint64_t, std::uint64_t>>;

// Keeps the reports of progress, and sets the cancel flag at report number `cancel_at` (0: never).
struct Watch {
    Reports reports;
    std::atomic<bool> cancel{false};
    std::size_t cancel_at = 0;

    vermilion::ContainerProgress progress() {
        return [this](std::uint64_t done, std::uint64_t total) {
            reports.emplace_back(done, total);
            if (reports.size() == cancel_at) {
                cancel = true;
            }
        };
    }
};

class ContainerFileTest : public project_test::FolderTest {
protected:
    // Makes `name` of `size` bytes in `folder` (the test's folder when empty), with `watch`.
    vermilion::Result<std::optional<ContainerFile>> make(Watch& watch, std::uint64_t size = kLeast,
                                                         const std::string& name = kName,
                                                         const std::string& folder = "") {
        return ContainerFile::make(folder.empty() ? root_ : at(folder), name, size,
                                   watch.progress(), &watch.cancel, ext4);
    }

    // "Could not VERB PATH: REASON" for `name` in the test's folder.
    std::string message(const char* verb, const std::string& name, const std::string& reason) {
        return std::string("Could not ") + verb + " " + at(name) + ": " + reason;
    }

    // Makes `name` a file of `size` bytes, all holes, permissions 0600.
    void sparse(const std::string& name, std::uint64_t size) {
        make_file(name, "");
        ASSERT_EQ(::truncate(at(name).c_str(), static_cast<off_t>(size)), 0);
        ASSERT_EQ(::chmod(at(name).c_str(), 0600), 0);
    }

    // The 4096-byte blocks of zeros among the bytes `from` to `to` of `name`.
    std::uint64_t zero_blocks(const std::string& name, std::uint64_t from, std::uint64_t to) {
        const int fd = ::open(at(name).c_str(), O_RDONLY | O_CLOEXEC);
        EXPECT_GE(fd, 0);
        std::vector<char> block(4096);
        const std::vector<char> zeros(4096);
        std::uint64_t count = 0;
        for (std::uint64_t at = from; at < to; at += 4096) {
            EXPECT_EQ(::pread(fd, block.data(), 4096, static_cast<off_t>(at)), 4096);
            count += block == zeros ? 1 : 0;
        }
        ::close(fd);
        return count;
    }

    // A size larger than the test's disk has free.
    std::uint64_t too_large() const {
        struct statvfs vfs {};
        EXPECT_EQ(::statvfs(root_.c_str(), &vfs), 0);
        return (vfs.f_bavail * vfs.f_frsize / kMiB + 1024) * kMiB;
    }
};

TEST(ContainerFileRules, TheFixedValues) {
    EXPECT_EQ(vermilion::kContainerGigabyte, 1073741824u);
    EXPECT_EQ(kLeast, 256 * kMiB);
    EXPECT_EQ(vermilion::kContainerSuggestedBytes, 5 * 1073741824ull);
    EXPECT_EQ(vermilion::kContainerBlockBytes, 4096u);
    EXPECT_EQ(vermilion::kContainerFillBytes, kMiB);
    EXPECT_EQ(vermilion::kContainerReportBytes, 64 * kMiB);
}

TEST(ContainerFileRules, OnlyFileSystemsOnThisComputersOwnDisk) {
    // ext2/3/4, XFS, Btrfs, F2FS, ZFS, FAT, exFAT, ntfs3.
    for (std::uint32_t local : {0xef53u, 0x58465342u, 0x9123683eu, 0xf2f52010u, 0x2fc12fc1u,
                                0x4d44u, 0x2011bab0u, 0x7366746eu}) {
        EXPECT_TRUE(vermilion::is_local_file_system(local)) << std::hex << local;
    }
    // FUSE, NFS, SMB, CIFS, SMB2, 9p, Ceph, tmpfs, overlay, eCryptfs, /proc, the old ntfs, none.
    for (std::uint32_t other :
         {0x65735546u, 0x6969u, 0x517bu, 0xff534d42u, 0xfe534d42u, 0x01021997u, 0x00c36400u,
          0x01021994u, 0x794c7630u, 0xf15fu, 0x9fa0u, 0x5346544eu, 0u}) {
        EXPECT_FALSE(vermilion::is_local_file_system(other)) << std::hex << other;
    }
}

TEST(ContainerFileRules, OnlyMountsOfTheseTypes) {
    for (const char* local : {"ext2", "ext3", "ext4", "xfs", "btrfs", "f2fs", "zfs", "vfat",
                              "msdos", "exfat", "ntfs3"}) {
        EXPECT_TRUE(vermilion::is_local_file_system_name(local)) << local;
    }
    for (const char* other : {"9p", "fuse", "fuse.sshfs", "fuseblk", "nfs", "nfs4", "cifs", "smb3",
                              "ceph", "tmpfs", "overlay", "ecryptfs", "proc", "ntfs", "EXT4", ""}) {
        EXPECT_FALSE(vermilion::is_local_file_system_name(other)) << other;
    }
}

TEST(ContainerFileRules, RoomForTheNewBytesAndOnePercentOfTheSize) {
    struct Case {
        std::uint64_t free_bytes, new_bytes, size;
        bool room;
    };
    constexpr std::uint64_t kMost = 0x7fffffffffffffffULL;
    for (const Case& c : std::vector<Case>{{1010 * kMiB, 1000 * kMiB, 1000 * kMiB, true},
                                           {1010 * kMiB - 1, 1000 * kMiB, 1000 * kMiB, false},
                                           {110 * kMiB, 100 * kMiB, 1000 * kMiB, true},
                                           {110 * kMiB - 1, 100 * kMiB, 1000 * kMiB, false},
                                           {1, 0, 199, true},
                                           {0, 0, 199, false},
                                           {UINT64_MAX, kMost, kMost, true},
                                           {5, 10, 0, false},
                                           {0, UINT64_MAX, UINT64_MAX, false}}) {
        EXPECT_EQ(vermilion::disk_has_room(c.free_bytes, c.new_bytes, c.size), c.room)
            << c.free_bytes << " " << c.new_bytes << " " << c.size;
    }
}

TEST_F(ContainerFileTest, MadeOfRandomBytesForItsOwnerAlone) {
    make_folder("real");
    make_link("via", "real");
    Watch watch;
    auto made = make(watch, kLeast, kName, "via");
    ASSERT_TRUE(made) << made.error().message;
    ASSERT_TRUE(made.value().has_value());
    const ContainerFile& file = *made.value();
    EXPECT_EQ(file.path(), at("real/" + kPart));
    EXPECT_EQ(file.size(), kLeast);
    EXPECT_EQ(::fcntl(file.fd(), F_GETFL) & O_ACCMODE, O_RDWR);
    EXPECT_EQ(::fcntl(file.fd(), F_GETFD), FD_CLOEXEC);
    struct stat folder {};
    struct stat real {};
    ASSERT_EQ(::fstat(file.folder(), &folder), 0);
    ASSERT_EQ(::stat(at("real").c_str(), &real), 0);
    EXPECT_TRUE(folder.st_dev == real.st_dev && folder.st_ino == real.st_ino);
    EXPECT_EQ(mode_of("real/" + kPart), 0600u);
    EXPECT_EQ(std::filesystem::file_size(at("real/" + kPart)), kLeast);
    EXPECT_EQ(zero_blocks("real/" + kPart, 0, kLeast), 0u);
    EXPECT_EQ(
        watch.reports,
        (Reports{
            {64 * kMiB, kLeast}, {128 * kMiB, kLeast}, {192 * kMiB, kLeast}, {kLeast, kLeast}}));
}

TEST_F(ContainerFileTest, ANameTakenIsLeftAsItWas) {
    make_file("file/" + kName, "kept");
    make_link("dangling/" + kName, at("missing"));
    make_link("link/" + kName, at("file/" + kName));
    make_folder("folder/" + kName);
    for (const char* folder : {"file", "dangling", "link", "folder"}) {
        Watch watch;
        auto made = make(watch, kLeast, kName, folder);
        ASSERT_TRUE(made) << made.error().message;
        EXPECT_FALSE(made.value().has_value()) << folder;
        EXPECT_TRUE(watch.reports.empty()) << folder;
    }
    EXPECT_EQ(text_of("file/" + kName), "kept");
    EXPECT_TRUE(is_link("link/" + kName));
    EXPECT_TRUE(is_link("dangling/" + kName));
    EXPECT_FALSE(std::filesystem::exists(at("missing")));
}

TEST_F(ContainerFileTest, CancelOrAFailedWriteRemovesTheFile) {
    Watch at_once;
    at_once.cancel = true;
    Watch midway;
    midway.cancel_at = 1;
    for (Watch* watch : {&at_once, &midway}) {
        auto made = make(*watch);
        ASSERT_FALSE(made);
        EXPECT_EQ(made.error().message,
                  message("make", kName, vermilion::kContainerCancelledReason));
        EXPECT_TRUE(names_in("").empty());
    }
    EXPECT_EQ(midway.reports.size(), 1u);
    Watch full;
    auto made = with_small_files(8 * kMiB, [&] { return make(full); });
    ASSERT_FALSE(made);
    EXPECT_EQ(made.error().message, message("make", kName, g_strerror(EFBIG)));
    EXPECT_TRUE(names_in("").empty());
}

TEST_F(ContainerFileTest, CancelRemovesOnlyTheFileItMade) {
    std::atomic<bool> cancel{false};
    const auto swap = [&](std::uint64_t, std::uint64_t) {
        std::filesystem::rename(at(kPart), at("moved"));
        make_file(kPart, "kept");
        cancel = true;
    };
    auto made = ContainerFile::make(root_, kName, kLeast, swap, &cancel, ext4);
    ASSERT_FALSE(made);
    EXPECT_EQ(text_of(kPart), "kept");
    EXPECT_EQ(std::filesystem::file_size(at("moved")), 64 * kMiB);
}

TEST_F(ContainerFileTest, MakingIsRefusedBeforeAnythingIsMade) {
    struct Case {
        std::string name;
        std::uint64_t size;
        std::string reason;
    };
    for (const Case& c :
         std::vector<Case>{{kName, 0, vermilion::kContainerSizeReason},
                           {kName, kLeast - 4096, vermilion::kContainerSizeReason},
                           {kName, kLeast + 1, vermilion::kContainerSizeReason},
                           {kName, 1ull << 63, vermilion::kContainerSizeReason},
                           {kName, too_large(), vermilion::kNoRoomReason},
                           {"0F3A7C1E.madder", kLeast, vermilion::kNotContainerNameReason},
                           {"../" + kName, kLeast, vermilion::kNotContainerNameReason}}) {
        Watch watch;
        auto made = make(watch, c.size, c.name);
        ASSERT_FALSE(made) << c.name << " " << c.size;
        EXPECT_EQ(made.error().message, message("make", c.name, c.reason));
    }
    EXPECT_TRUE(names_in("").empty());
    make_file("plain", "x");
    for (const auto& [folder, error] : {std::pair{"missing", ENOENT}, {"plain", ENOTDIR}}) {
        Watch watch;
        auto made = make(watch, kLeast, kName, folder);
        ASSERT_FALSE(made) << folder;
        EXPECT_EQ(made.error().message,
                  message("make", std::string(folder) + "/" + kName, g_strerror(error)));
    }
}

TEST_F(ContainerFileTest, OnlyOnThisComputersOwnDisk) {
    make_folder("new");
    auto made = ContainerFile::make(at("new"), kName, kLeast, {}, nullptr, nfs);
    ASSERT_FALSE(made);
    EXPECT_EQ(made.error().message, message("make", "new/" + kName, vermilion::kNotLocalReason));
    EXPECT_TRUE(names_in("new").empty());
    sparse(kName, kLeast);
    auto opened = ContainerFile::open(at(kName), fuse);
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().message, message("open", kName, vermilion::kNotLocalReason));
    auto file = ContainerFile::open(at(kName), ext4);
    ASSERT_TRUE(file) << file.error().message;
    const auto grown = file.value().grow(kLeast + kMiB, {}, nullptr, nfs);
    ASSERT_FALSE(grown);
    EXPECT_EQ(grown.error().message, message("grow", kName, vermilion::kNotLocalReason));
    EXPECT_EQ(std::filesystem::file_size(at(kName)), kLeast);
    // A 9p share whose statfs() says ext4: its mount's type in the kernel's table says 9p.
    made = ContainerFile::make(at("new"), kName, kLeast, {}, nullptr, nine_p);
    ASSERT_FALSE(made);
    EXPECT_EQ(made.error().message, message("make", "new/" + kName, vermilion::kNotLocalReason));
    opened = ContainerFile::open(at(kName), nine_p);
    ASSERT_FALSE(opened);
    EXPECT_EQ(opened.error().message, message("open", kName, vermilion::kNotLocalReason));
    // The real fstatfs() and mount table: /proc is on no disk.
    made = ContainerFile::make("/proc", kName, kLeast, {}, nullptr);
    ASSERT_FALSE(made);
    EXPECT_EQ(made.error().message,
              "Could not make /proc/" + kName + ": " + vermilion::kNotLocalReason);
}

TEST_F(ContainerFileTest, OpenedForUseThroughItsRealFolder) {
    make_folder("real");
    make_link("via", "real");
    sparse("real/" + kName, kLeast + 4096);
    auto file = ContainerFile::open(at("via/" + kName), ext4);
    ASSERT_TRUE(file) << file.error().message;
    EXPECT_EQ(file.value().path(), at("real/" + kName));
    EXPECT_EQ(file.value().size(), kLeast + 4096);
    EXPECT_EQ(::fcntl(file.value().fd(), F_GETFL) & O_ACCMODE, O_RDWR);
    EXPECT_EQ(::fcntl(file.value().fd(), F_GETFD), FD_CLOEXEC);
    // Its folder is kept open, the real one, for the header backup beside it.
    struct stat folder {};
    struct stat real {};
    ASSERT_EQ(::fstat(file.value().folder(), &folder), 0);
    ASSERT_EQ(::stat(at("real").c_str(), &real), 0);
    EXPECT_TRUE(folder.st_dev == real.st_dev && folder.st_ino == real.st_ino);
    EXPECT_EQ(::fcntl(file.value().folder(), F_GETFD), FD_CLOEXEC);
    ContainerFile moved = std::move(file).value();
    EXPECT_GE(moved.folder(), 0);
}

TEST_F(ContainerFileTest, OpeningIsRefusedForAnythingButItsOwnersContainer) {
    sparse("small.madder", kLeast - 4096);
    sparse("odd.madder", kLeast + 1);
    sparse("named.img", kLeast);
    sparse("target.madder", kLeast);
    make_link("link.madder", at("target.madder"));
    make_folder("folder.madder");
    ASSERT_EQ(::mkfifo(at("fifo.madder").c_str(), 0600), 0);
    const std::string not_ours = vermilion::luks_not_ours_reason("a size Vermilion does not make");
    std::vector<std::pair<std::string, std::string>> cases = {
        {"small.madder", not_ours},
        {"odd.madder", not_ours},
        {"named.img", vermilion::kNotPvpReason},
        {"link.madder", vermilion::kLinkReason},
        {"folder.madder", g_strerror(EISDIR)},
        {"fifo.madder", vermilion::kNotPlainFileReason},
        {"missing.madder", g_strerror(ENOENT)},
        {"missing/" + kName, g_strerror(ENOENT)}};
    if (::geteuid() == 0) {
        sparse("other.madder", kLeast);
        ASSERT_EQ(::chown(at("other.madder").c_str(), 65534, 65534), 0);
        cases.emplace_back("other.madder", vermilion::kOtherOwnerReason);
    }
    for (const auto& [name, reason] : cases) {
        auto file = ContainerFile::open(at(name), ext4);
        ASSERT_FALSE(file) << name;
        EXPECT_EQ(file.error().message, message("open", name, reason));
    }
}

TEST_F(ContainerFileTest, GrownByRandomBytesAfterWhatItHeld) {
    sparse(kName, kLeast);
    auto file = ContainerFile::open(at(kName), ext4);
    ASSERT_TRUE(file) << file.error().message;
    const std::uint64_t size = kLeast + 8 * kMiB + 4096;
    Watch watch;
    const auto grown = file.value().grow(size, watch.progress(), &watch.cancel, ext4);
    ASSERT_TRUE(grown) << grown.error().message;
    EXPECT_EQ(file.value().size(), size);
    EXPECT_EQ(std::filesystem::file_size(at(kName)), size);
    EXPECT_EQ(zero_blocks(kName, 0, kLeast), kLeast / 4096);
    EXPECT_EQ(zero_blocks(kName, kLeast, size), 0u);
    EXPECT_EQ(watch.reports, (Reports{{size - kLeast, size - kLeast}}));
}

TEST_F(ContainerFileTest, CancelOrAFailedWriteCutsTheFileBack) {
    sparse(kName, kLeast);
    auto file = ContainerFile::open(at(kName), ext4);
    ASSERT_TRUE(file) << file.error().message;
    Watch midway;
    midway.cancel_at = 1;
    auto grown = file.value().grow(kLeast + 128 * kMiB, midway.progress(), &midway.cancel, ext4);
    ASSERT_FALSE(grown);
    EXPECT_EQ(grown.error().message, message("grow", kName, vermilion::kContainerCancelledReason));
    EXPECT_EQ(std::filesystem::file_size(at(kName)), kLeast);
    Watch full;
    grown = with_small_files(kLeast + 8 * kMiB, [&] {
        return file.value().grow(kLeast + 64 * kMiB, full.progress(), &full.cancel, ext4);
    });
    ASSERT_FALSE(grown);
    EXPECT_EQ(grown.error().message, message("grow", kName, g_strerror(EFBIG)));
    EXPECT_EQ(std::filesystem::file_size(at(kName)), kLeast);
    EXPECT_EQ(file.value().size(), kLeast);
}

TEST_F(ContainerFileTest, GrowingIsRefusedBeforeAnythingChanges) {
    sparse(kName, kLeast + kMiB);
    auto file = ContainerFile::open(at(kName), ext4);
    ASSERT_TRUE(file) << file.error().message;
    for (const auto& [size, reason] : std::vector<std::pair<std::uint64_t, std::string>>{
             {kLeast, vermilion::kNotLargerReason},
             {kLeast + kMiB, vermilion::kNotLargerReason},
             {kLeast + kMiB + 1, vermilion::kContainerSizeReason},
             {too_large(), vermilion::kNoRoomReason}}) {
        Watch watch;
        const auto grown = file.value().grow(size, watch.progress(), &watch.cancel, ext4);
        ASSERT_FALSE(grown) << size;
        EXPECT_EQ(grown.error().message, message("grow", kName, reason));
        EXPECT_EQ(std::filesystem::file_size(at(kName)), kLeast + kMiB);
    }
}

} // namespace
