// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The fixture of the header backup's tests: header areas the real cryptsetup made at a cheap cost
// (before and after a change of the password), put in the container or beside it as its backup,
// and the real cryptsetup asked which password opens what is left.

#pragma once

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <filesystem>
#include <string>

#include "container_fixture.h"
#include "project/header_backup.h"

namespace container_test {

class BackupTest : public ContainerTest {
protected:
    // The container as open_sparse() makes it, both keys in: its area then is made_; after its
    // password is changed to kNewPassword, changed_. The file is left holding changed_.
    void make_areas() {
        const int fd = ::open(file_.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        ASSERT_EQ(::ftruncate(fd, kTestBytes), 0);
        const vermilion::LuksTool tool = vermilion::LuksTool::find().value();
        ASSERT_EQ(tool.format(fd, uuid_, kPassphrase, rules_.cost).reason, "");
        ASSERT_EQ(tool.add_key(fd, 1, kPassphrase, recovery_, rules_.cost).reason, "");
        made_ = vermilion::read_header_area(fd).value();
        ASSERT_EQ(tool.change_password(fd, kPassphrase, kNewPassword, rules_.cost).reason, "");
        changed_ = vermilion::read_header_area(fd).value();
        ::close(fd);
    }
    std::string backup_name() const { return "made/." + digits_ + ".madder.header"; }
    std::string area() const {
        return contents("made/" + digits_ + ".madder").substr(0, kAreaBytes);
    }
    std::string backup() const { return contents(backup_name()); }
    // The bytes of the file `name`, read at once (text_of() reads a byte at a time).
    std::string contents(const std::string& name) const {
        gchar* bytes = nullptr;
        gsize size = 0;
        const bool read = g_file_get_contents(at(name).c_str(), &bytes, &size, nullptr);
        std::string whole = read ? std::string(bytes, size) : std::string();
        g_free(bytes);
        return whole;
    }
    void put_area(const std::string& bytes) const {
        const int fd = ::open(file_.c_str(), O_WRONLY | O_CLOEXEC);
        EXPECT_EQ(::pwrite(fd, bytes.data(), bytes.size(), 0), static_cast<ssize_t>(bytes.size()));
        ::close(fd);
    }
    // `bytes` as the backup, as Vermilion writes it (mode 0600).
    void put_backup(const std::string& bytes) const {
        make_file(backup_name(), bytes);
        EXPECT_EQ(::chmod(at(backup_name()).c_str(), 0600), 0);
    }
    // The backup's inode: a new backup is renamed in, so another number means it was written.
    ino_t backup_inode() const {
        struct stat st {};
        return ::lstat(at(backup_name()).c_str(), &st) == 0 ? st.st_ino : 0;
    }
    // An open with `secret`, which the fake takes when it is either password or the recovery key;
    // the mount table shows the next cleartext device the fake makes.
    vermilion::OpenOutcome open(const std::string& secret = kNewPassword,
                                ContainerKey key = ContainerKey::Password) {
        fake_->set_script({{kPassphrase, kNewPassword, recovery_}, mount_, "ext4"});
        mounted_at(unlocked_);
        vermilion::OpenOutcome opened =
            vermilion::open_container(*client_, file_, key, secret, rules_);
        unlocked_ += opened ? 1 : 0;
        return opened;
    }
    // Whether `password` opens the password's key slot of the container's header area now, by the
    // real cryptsetup (luksChangeKey, which counts no other slot's key) on a copy of it.
    bool opens(const std::string& password) const {
        const std::string probe = at("probe");
        make_file("probe", area());
        const int fd = ::open(probe.c_str(), O_RDWR | O_CLOEXEC);
        const vermilion::LuksTool tool = vermilion::LuksTool::find().value();
        const bool done =
            tool.change_password(fd, password, "a probe password of 15+", rules_.cost).outcome ==
            vermilion::LuksOutcome::Done;
        ::close(fd);
        std::filesystem::remove(probe);
        return done;
    }

    static constexpr std::size_t kAreaBytes = vermilion::kHeaderAreaBytes;
    static constexpr std::size_t kCopyBytes = vermilion::kLuksCopyBytes;
    std::string made_, changed_;
    int unlocked_ = 0;
};

} // namespace container_test
