// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fixture of the tests that make, grow and change the keys of a container: the fake udisks, the
// rules at a cheap cost with random bytes the tests know, and short ways to make or open one and
// look at what was done.

#pragma once

#include <fcntl.h>
#include <gtest/gtest.h>
#include <linux/magic.h>
#include <sys/prctl.h>
#include <unistd.h>

#include <atomic>
#include <cstring>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "fake_udisks.h"
#include "project/container_make.h"
#include "project/container_name.h"
#include "project/recovery_key.h"
#include "project_test_util.h"

namespace container_test {

using fake_udisks::kPassphrase;
using vermilion::ChangeOutcome;
using vermilion::ContainerFailure;
using vermilion::ContainerKey;
using vermilion::LuksSlots;
using vermilion::MakeOutcome;

inline const std::string kName = "Plans for the harbour";
inline const std::string kNewPassword = "another password of 15+";
inline const std::string kFailed = "org.freedesktop.UDisks2.Error.Failed";
inline const std::string kNoAsk = "{'auth.no_user_interaction': <true>}";
inline const std::string kMade = "LoopSetup Unlock SetAutoclear Format SetLabel Mount";
inline constexpr std::uint64_t kMiB = 1048576;
// The tests' least container, as they take a cheap cost: the 16 MiB header and 16 MiB of data.
inline constexpr std::uint64_t kTestBytes = 32 * kMiB;

// Gives the same bytes at every draw, so the tests know the UUID and the recovery key.
inline std::atomic<int> g_draws{0};
inline bool same_bytes(unsigned char* out, std::size_t size) {
    ++g_draws;
    std::memset(out, 0x5a, size);
    return true;
}

// The file system the tests ask for: ext4, or FAT (vfat) by its statfs type.
template <std::uint32_t kType>
vermilion::Result<vermilion::FileSystemType> file_system_as(int) {
    return vermilion::Result<vermilion::FileSystemType>::ok(
        {kType, kType == MSDOS_SUPER_MAGIC ? "vfat" : "ext4"});
}

class ContainerTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        ASSERT_TRUE(vermilion::LuksTool::find())
            << "cryptsetup is not installed: these tests need it (the package cryptsetup-bin)";
        fake_ = std::make_unique<fake_udisks::FakeUdisks>();
        GDBusConnection* bus = fake_->connect();
        ASSERT_NE(bus, nullptr);
        client_.emplace(bus);
        g_object_unref(bus);
        const vermilion::KeySources same{same_bytes, nullptr};
        uuid_ = vermilion::make_container_uuid(same).value();
        recovery_ = vermilion::make_recovery_key(same).value();
        digits_ = uuid_.substr(0, 8);
        file_ = at("made/" + digits_ + ".madder");
        mount_ = at("media/person/" + digits_);
        make_folder("media/person/" + digits_);
        make_folder("made");
        fake_->set_script({{kPassphrase, recovery_}, mount_, ""}); // no file system before Format
        mounted_at(0);
        rules_.cost = {32, 4, 4};
        rules_.floor = {32, 4};
        rules_.places = {{at("media")}, "person"};
        rules_.mount_table = [this] { return vermilion::Result<std::string>::ok(table_); };
        rules_.file_system = file_system_as<EXT4_SUPER_MAGIC>;
        rules_.sources = same;
        rules_.least_bytes = kTestBytes;
        g_draws = 0;
    }
    void TearDown() override {
        ::prctl(PR_SET_DUMPABLE, 1, 0, 0, 0); // the make never sets it back; the tests do
        client_.reset();
        fake_.reset();
        FolderTest::TearDown();
    }

    // The mount table: the cleartext device 252:N mounted at `point`, as udisks mounts it.
    void mounted_at(int n, const std::string& point = "", const std::string& options = "nodev") {
        table_ = "54 29 252:" + std::to_string(n) + " / " + (point.empty() ? mount_ : point) +
                 " rw,nosuid," + options + ",relatime shared:1 - ext4 /dev/mapper/luks rw\n";
    }
    MakeOutcome make() {
        const auto told = [this](std::uint64_t done, std::uint64_t total) {
            cancel_ = cancel_ || (cancel_at_end_ && done == total);
        };
        return vermilion::make_container(*client_, at("made"), size_, name_, password_, rules_,
                                         told, &cancel_);
    }
    // A container as make() leaves it but sparse, its header made by cryptsetup, then opened, the
    // fake taking the times of `script` (its other fields are the fixture's).
    vermilion::OpenOutcome open_sparse(fake_udisks::Script script = {}) {
        const int fd = ::open(file_.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        EXPECT_EQ(::ftruncate(fd, kTestBytes), 0);
        const vermilion::LuksTool tool = vermilion::LuksTool::find().value();
        EXPECT_EQ(tool.format(fd, uuid_, kPassphrase, rules_.cost).reason, "");
        EXPECT_EQ(tool.add_key(fd, 1, kPassphrase, recovery_, rules_.cost).reason, "");
        ::close(fd);
        script.passphrases = {kPassphrase, recovery_};
        script.mount_point = mount_;
        script.cleartext_type = "ext4";
        fake_->set_script(script);
        return vermilion::open_container(*client_, file_, ContainerKey::Password, kPassphrase,
                                         rules_);
    }
    std::string file_header() const {
        const int fd = ::open(file_.c_str(), O_RDONLY | O_CLOEXEC);
        std::string bytes = vermilion::read_header_bytes(fd).value();
        ::close(fd);
        return bytes;
    }
    std::uint64_t file_size() const { return std::filesystem::file_size(file_); }
    // The methods the fake was called with, joined by spaces.
    std::string methods() const {
        std::string joined;
        for (const auto& call : fake_->calls()) {
            joined += (joined.empty() ? "" : " ") + call.method.substr(call.method.find('.') + 1);
        }
        return joined;
    }
    void expect_nothing_attached() const {
        EXPECT_FALSE(fake_->has(fake_udisks::kBlocks + "dm_2d0"));
        const auto loops = client_->loops_with_backing_file(file_);
        EXPECT_TRUE(loops ? loops.value().empty()
                          : loops.error().failure == vermilion::UdisksFailure::NoUdisks);
    }
    // A cryptsetup that writes the command it runs into the file "ran", then runs the real one,
    // and after luksAddKey also `after_add_key` (another command of the real one) on the container.
    std::function<vermilion::Result<vermilion::LuksTool>()>
    logging_tool(const std::string& after_add_key = "") const {
        const std::string real = "'" + vermilion::LuksTool::find().value().program() + "' ";
        make_file("cryptsetup", "#!/bin/sh\necho \"$1\" >> '" + at("ran") + "'\n" + real +
                                    "\"$@\" || exit $?\n" +
                                    (after_add_key.empty() ? ""
                                                           : "[ \"$1\" != luksAddKey ] || " + real +
                                                                 after_add_key + " /dev/fd/3\n"));
        std::filesystem::permissions(at("cryptsetup"), std::filesystem::perms::owner_all);
        const std::string program = at("cryptsetup");
        return [program] {
            return vermilion::Result<vermilion::LuksTool>::ok(vermilion::LuksTool(program));
        };
    }
    // The commands the logging_tool() ran, joined by spaces.
    std::string ran() const {
        const std::string text = text_of("ran");
        gchar** lines = g_strsplit(text == "<none>" ? "" : text.c_str(), "\n", -1);
        g_autofree gchar* joined = g_strjoinv(" ", lines);
        g_strfreev(lines);
        return g_strstrip(joined);
    }
    // Whether leases work where the tests run (not on every file system).
    bool leases_work() const {
        const int fd = ::open(at("lease").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        const auto lease = vermilion::FileLease::take(fd);
        const bool held = lease && lease.value().held();
        ::close(fd);
        return held;
    }

    std::unique_ptr<fake_udisks::FakeUdisks> fake_;
    std::optional<vermilion::UdisksClient> client_;
    vermilion::KeyRules rules_;
    std::atomic<bool> cancel_{false};
    bool cancel_at_end_ = false;
    std::uint64_t size_ = kTestBytes;
    std::string name_ = kName;
    std::string password_ = kPassphrase;
    std::string uuid_, recovery_, digits_, file_, mount_, table_;
};

} // namespace container_test
