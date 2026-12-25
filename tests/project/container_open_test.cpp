// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the open and the lock against the fake udisks, on container files whose header the real
// cryptsetup made at a cheap cost: the order of the calls, every failure undone at once, a header
// or plaintext written in after the check, another program at the file, a container already
// unlocked, the recovery key, and the lock's own cases. They fail without cryptsetup.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <linux/magic.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fake_udisks.h"
#include "plain_ext4.h"
#include "project/container_name.h"
#include "project/container_open.h"
#include "project/luks_tool.h"
#include "project/recovery_key.h"
#include "project_test_util.h"

namespace {

using fake_udisks::kPassphrase;
using vermilion::ContainerFailure;
using vermilion::ContainerKey;
using vermilion::OpenOutcome;

const std::string kRecoveryKey = "0123456789ABCDEFGHJKMNPQRSTVWXYZ01234567";
const std::string kTyped = "01234-56789-abcde-fghjk-mnpqr-stvwx-yz012-34567";
const std::string kFailed = "org.freedesktop.UDisks2.Error.Failed";
const std::string kNotAuthorized = "org.freedesktop.UDisks2.Error.NotAuthorizedCanObtain";
const std::string kOpened = "LoopSetup Unlock SetAutoclear SetLabel Mount";

vermilion::Result<vermilion::FileSystemType> ext4(int) {
    return vermilion::Result<vermilion::FileSystemType>::ok({EXT4_SUPER_MAGIC, "ext4"});
}

// The headers cryptsetup wrote: both key slots, and slot 1 alone (a reset cut short).
struct Headers {
    std::string uuid, both, recovery_only;
};

const Headers& headers() {
    static const Headers made = [] {
        Headers made;
        const auto tool = vermilion::LuksTool::find();
        if (!tool) {
            return made;
        }
        gchar* folder = g_dir_make_tmp("vermilion-open-XXXXXX", nullptr);
        const std::string file = std::string(folder) + "/c.madder";
        const int fd = ::open(file.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
        EXPECT_EQ(::ftruncate(fd, 17 * 1024 * 1024), 0);
        made.uuid = vermilion::make_container_uuid(vermilion::system_key_sources()).value();
        const vermilion::ContainerCost cheap{32, 4, 4};
        EXPECT_EQ(tool.value().format(fd, made.uuid, kPassphrase, cheap).reason, "");
        EXPECT_EQ(tool.value().add_key(fd, 1, kPassphrase, kRecoveryKey, cheap).reason, "");
        made.both = vermilion::read_header_bytes(fd).value();
        EXPECT_EQ(tool.value().kill_password(fd, kRecoveryKey).reason, "");
        made.recovery_only = vermilion::read_header_bytes(fd).value();
        ::close(fd);
        std::filesystem::remove_all(folder);
        g_free(folder);
        return made;
    }();
    return made;
}

class ContainerOpenTest : public project_test::FolderTest {
protected:
    void SetUp() override {
        FolderTest::SetUp();
        ASSERT_FALSE(headers().both.empty())
            << "cryptsetup is not installed: these tests need it (the package cryptsetup-bin)";
        fake_ = std::make_unique<fake_udisks::FakeUdisks>();
        GDBusConnection* bus = fake_->connect();
        ASSERT_NE(bus, nullptr);
        client_.emplace(bus);
        g_object_unref(bus);
        digits_ = headers().uuid.substr(0, 8);
        file_ = at(digits_ + ".madder");
        mount_ = at("media/person/" + digits_);
        make_folder("media/person/" + digits_);
        write_container(headers().both);
        script({kPassphrase}, mount_);
        mounted_at(mount_, 0);
        rules_.floor = {32, 4};
        rules_.places = {{at("media")}, "person"};
        rules_.mount_table = [this] { return vermilion::Result<std::string>::ok(table_); };
        rules_.file_system = ext4;
    }
    void TearDown() override {
        ::prctl(PR_SET_DUMPABLE, 1, 0, 0, 0); // the open never sets it back; the tests do
        client_.reset();
        fake_.reset();
        FolderTest::TearDown();
    }

    // The container file: 256 MiB, sparse, `header` at its start.
    void write_container(const std::string& header) {
        make_file(digits_ + ".madder", header);
        std::filesystem::resize_file(file_, vermilion::kContainerLeastBytes);
    }
    void script(const std::vector<std::string>& passphrases, const std::string& point,
                const std::string& type = "ext4") {
        fake_->set_script({passphrases, point, type});
    }
    // The mount table: the cleartext device 252:N mounted at `point`, as udisks mounts it.
    void mounted_at(const std::string& point, int n, const std::string& options = "nosuid,nodev") {
        table_ = "26 1 253:1 / / rw,relatime shared:1 - ext4 /dev/vda rw\n54 29 252:" +
                 std::to_string(n) + " / " + point + " rw," + options +
                 ",relatime shared:137 - ext4 /dev/mapper/luks rw,errors=remount-ro\n";
    }
    // Writes `bytes` at `offset` through the descriptor udisks received: the loop device's, or that
    // of a program holding the file open since before the open, which no new open shows.
    std::function<void()> write_in(std::uint64_t offset, const std::string& bytes) {
        return [this, offset, bytes] {
            EXPECT_EQ(::pwrite(fake_->received_fd(), bytes.data(), bytes.size(), offset),
                      static_cast<ssize_t>(bytes.size()));
        };
    }
    OpenOutcome open(ContainerKey key = ContainerKey::Password,
                     const std::string& secret = kPassphrase) {
        return vermilion::open_container(*client_, file_, key, secret, rules_, &cancel_);
    }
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
    // Whether leases work where the tests run (not on every file system).
    bool leases_work() const {
        const int fd = ::open(file_.c_str(), O_RDWR | O_CLOEXEC);
        const auto lease = vermilion::FileLease::take(fd);
        const bool held = lease && lease.value().held();
        ::close(fd);
        return held;
    }

    std::unique_ptr<fake_udisks::FakeUdisks> fake_;
    std::optional<vermilion::UdisksClient> client_;
    vermilion::OpenRules rules_;
    std::atomic<bool> cancel_{false};
    std::string digits_, file_, mount_, table_;
};

TEST_F(ContainerOpenTest, OpensInOrderAndLocks) {
    std::optional<OpenOutcome> opened = open();
    ASSERT_TRUE(*opened) << opened->message;
    const vermilion::ContainerSession& session = *opened->session;
    EXPECT_EQ(methods(), kOpened);
    EXPECT_EQ(fake_->calls()[3].arguments,
              "('" + digits_ + "', {'auth.no_user_interaction': <true>})");
    EXPECT_EQ(::prctl(PR_GET_DUMPABLE, 0, 0, 0, 0), 0);
    EXPECT_EQ(session.path(), file_);
    EXPECT_EQ(session.mount_point(), mount_);
    EXPECT_EQ(session.facts().uuid, headers().uuid);
    EXPECT_EQ(session.facts().digits, digits_);
    EXPECT_EQ(session.facts().header, headers().both);
    EXPECT_FALSE(session.facts().read_only);
    EXPECT_FALSE(session.facts().needs_new_password);
    struct stat mine {
    }, given{};
    ASSERT_EQ(::fstat(session.fd(), &mine), 0);
    ASSERT_EQ(::fstat(fake_->received_fd(), &given), 0);
    EXPECT_EQ(mine.st_ino, given.st_ino);
    // The lease ended with the open: another program opens the file without waiting.
    const int other = ::open(file_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    EXPECT_GE(other, 0);
    ::close(other);
    const vermilion::LockReport report = vermilion::lock_container(*opened->session);
    EXPECT_TRUE(report.locked);
    EXPECT_EQ(report.reason, "");
    EXPECT_EQ(methods(), kOpened + " Unmount Lock"); // with Autoclear, the loop went at Lock
    EXPECT_EQ(opened->session->fd(), -1);
    expect_nothing_attached();
    opened.reset();
    EXPECT_EQ(methods(), kOpened + " Unmount Lock");
}

class ContainerOpenFails;

struct Failure {
    std::string name;
    std::function<void(ContainerOpenFails&)> arrange;
    ContainerFailure failure;
    std::string reason;  // found in the message
    std::string methods; // every call, the undoing included
};

class ContainerOpenFails : public ContainerOpenTest, public ::testing::WithParamInterface<Failure> {
public:
    using ContainerOpenTest::cancel_;
    using ContainerOpenTest::fake_;
    using ContainerOpenTest::mount_;
    using ContainerOpenTest::mounted_at;
    using ContainerOpenTest::script;
    using ContainerOpenTest::write_in;
};

TEST_P(ContainerOpenFails, AndEverythingIsUndoneAtOnce) {
    GetParam().arrange(*this);
    const OpenOutcome outcome = open();
    ASSERT_FALSE(outcome);
    EXPECT_EQ(outcome.failure, GetParam().failure);
    EXPECT_EQ(outcome.message.rfind("Could not open " + file_ + ": ", 0), 0u) << outcome.message;
    EXPECT_NE(outcome.message.find(GetParam().reason), std::string::npos) << outcome.message;
    EXPECT_EQ(outcome.message.find("locked again"), std::string::npos) << outcome.message;
    EXPECT_EQ(methods(), GetParam().methods);
    expect_nothing_attached();
}

using Open = ContainerOpenFails;
const std::string kPlain = project_test::plain_ext4_superblock();
const std::string kAtUnlock = "LoopSetup Unlock SetAutoclear Lock";
const std::string kAtMount = kOpened + " Unmount Lock";

INSTANTIATE_TEST_SUITE_P(
    Each, ContainerOpenFails,
    ::testing::ValuesIn(std::vector<Failure>{
        {"NotAtTheScreen",
         [](Open& t) {
             t.fake_->fail_next("Manager.LoopSetup", "org.freedesktop.UDisks2.Error.NotAuthorized",
                                "x");
         },
         ContainerFailure::NotAuthorized, "a session at this computer's screen", "LoopSetup"},
        {"WrongPassword", [](Open& t) { t.script({"another password"}, t.mount_); },
         ContainerFailure::WrongKey, vermilion::kLuksWrongKeyReason, "LoopSetup Unlock Delete"},
        {"Autoclear", [](Open& t) { t.fake_->fail_next("Loop.SetAutoclear", kFailed, "x"); },
         ContainerFailure::Refused, "SetAutoclear failed", kAtUnlock + " Delete"},
        {"HeaderAfterCheck",
         [](Open& t) { t.fake_->before_next("Encrypted.Unlock", t.write_in(100, "x")); },
         ContainerFailure::Refused, vermilion::kHeaderChangedReason, kAtUnlock},
        {"PlainDataBeforeUnlock",
         [](Open& t) {
             t.fake_->before_next("Encrypted.Unlock",
                                  t.write_in(vermilion::kSuperblockOffset, kPlain));
         },
         ContainerFailure::Refused, vermilion::kPlainDataReason, kAtUnlock},
        {"NotExt4", [](Open& t) { t.script({kPassphrase}, t.mount_, "btrfs"); },
         ContainerFailure::Refused, vermilion::kNotExt4Reason, kAtUnlock},
        {"CancelBeforeUnlock",
         [](Open& t) { t.fake_->before_next("Manager.LoopSetup", [&t] { t.cancel_ = true; }); },
         ContainerFailure::Cancelled, vermilion::kContainerCancelledReason, "LoopSetup Delete"},
        {"CancelBeforeMount",
         [](Open& t) { t.fake_->before_next("Loop.SetAutoclear", [&t] { t.cancel_ = true; }); },
         ContainerFailure::Cancelled, vermilion::kContainerCancelledReason, kAtUnlock},
        {"Label", [](Open& t) { t.fake_->fail_next("Filesystem.SetLabel", kFailed, "x"); },
         ContainerFailure::Refused, "SetLabel failed",
         "LoopSetup Unlock SetAutoclear SetLabel Lock"},
        {"Mount", [](Open& t) { t.fake_->fail_next("Filesystem.Mount", kFailed, "x"); },
         ContainerFailure::Refused, "Mount failed", kOpened + " Lock"},
        {"Elsewhere",
         [](Open& t) {
             t.script({kPassphrase}, t.mount_ + "x");
             t.mounted_at(t.mount_ + "x", 0);
         },
         ContainerFailure::Refused, "it was mounted at", kAtMount},
        {"LeftoverFolder",
         [](Open& t) {
             t.script({kPassphrase}, t.mount_ + "1");
             t.mounted_at(t.mount_ + "1", 0);
         },
         ContainerFailure::Refused, ": sudo rmdir ", kAtMount},
        {"NoNosuid", [](Open& t) { t.mounted_at(t.mount_, 0, "nodev"); }, ContainerFailure::Refused,
         vermilion::kMountReason, kAtMount},
        {"AnotherDevice", [](Open& t) { t.mounted_at(t.mount_, 1); }, ContainerFailure::Refused,
         vermilion::kMountReason, kAtMount},
        {"HeaderAtMount",
         [](Open& t) { t.fake_->before_next("Filesystem.Mount", t.write_in(20000, "x")); },
         ContainerFailure::Refused, vermilion::kHeaderChangedReason, kAtMount},
        {"PlainDataAtMount",
         [](Open& t) {
             t.fake_->before_next("Filesystem.Mount",
                                  t.write_in(vermilion::kSuperblockOffset, kPlain));
         },
         ContainerFailure::Refused, vermilion::kPlainDataReason, kAtMount},
        {"NoUdisks", [](Open& t) { t.fake_->drop_name(); }, ContainerFailure::NoUdisks,
         vermilion::kNoUdisksReason, ""},
    }),
    [](const ::testing::TestParamInfo<Failure>& info) { return info.param.name; });

TEST_F(ContainerOpenTest, ARefusedHeaderOrKeyAsksNothingOfUdisks) {
    std::string damaged = headers().both;
    damaged[5000] ^= 1;
    write_container(damaged);
    const OpenOutcome refused = open();
    EXPECT_NE(refused.message.find("it was not made by Vermilion or is damaged"), std::string::npos)
        << refused.message;
    EXPECT_EQ(::prctl(PR_GET_DUMPABLE, 0, 0, 0, 0), 0); // before its first byte was read
    write_container(headers().recovery_only);
    EXPECT_EQ(open().message, "Could not open " + file_ + ": " + vermilion::kResetCutShortReason);
    const OpenOutcome typo = open(ContainerKey::RecoveryKey, kTyped + "U");
    EXPECT_EQ(typo.failure, ContainerFailure::WrongKey);
    EXPECT_EQ(typo.message, vermilion::kNotRecoveryKeyMessage);
    EXPECT_EQ(methods(), "");
}

TEST_F(ContainerOpenTest, TheRecoveryKeyAsTypedOpensAContainerLeftWithItAlone) {
    write_container(headers().recovery_only);
    script({kRecoveryKey}, mount_);
    std::optional<OpenOutcome> opened = open(ContainerKey::RecoveryKey, kTyped);
    ASSERT_TRUE(*opened) << opened->message;
    EXPECT_TRUE(opened->session->facts().needs_new_password);
    EXPECT_EQ(fake_->calls()[1].arguments,
              "('" + kRecoveryKey + "', {'auth.no_user_interaction': <true>})");
    opened.reset();
    // An older header in its place: without the backup, whose newer header would be written back
    // over it (container_backup_test.cpp).
    write_container(headers().both);
    std::filesystem::remove(at("." + digits_ + ".madder.header"));
    mounted_at(mount_, 1);
    opened.emplace(open(ContainerKey::RecoveryKey, kTyped));
    ASSERT_TRUE(*opened) << opened->message;
    EXPECT_FALSE(opened->session->facts().needs_new_password);
}

TEST_F(ContainerOpenTest, AnotherProgramWithTheFileOpenStopsIt) {
    if (!leases_work()) {
        GTEST_SKIP() << "this file system gives no leases";
    }
    const int other = ::open(file_.c_str(), O_RDONLY | O_CLOEXEC);
    EXPECT_EQ(open().message, "Could not open " + file_ + ": " + vermilion::kOtherProgramReason);
    EXPECT_EQ(methods(), "");
    ::close(other);
    // One that opens it while udisks unlocks it waits, and is seen at the next check.
    fake_->before_next("Encrypted.Unlock", [this] {
        EXPECT_EQ(::open(file_.c_str(), O_WRONLY | O_NONBLOCK | O_CLOEXEC), -1);
    });
    const OpenOutcome seen = open();
    EXPECT_NE(seen.message.find(vermilion::kOtherProgramReason), std::string::npos);
    EXPECT_EQ(methods(), kAtUnlock);
    expect_nothing_attached();
}

TEST_F(ContainerOpenTest, AContainerUnlockedOutsideIsNeverUsedAndCanBeLocked) {
    {
        OpenOutcome crashed = open();
        ASSERT_TRUE(crashed) << crashed.message;
        crashed.session->release(); // as an IDE that ended without locking
    }
    const OpenOutcome again = open();
    EXPECT_EQ(again.failure, ContainerFailure::AlreadyUnlocked);
    EXPECT_EQ(again.message, "Could not open " + file_ + ": " + vermilion::kAlreadyUnlockedReason);
    EXPECT_EQ(methods(), kOpened);
    const vermilion::LockReport report = vermilion::lock_outside(*client_, file_);
    EXPECT_TRUE(report.locked);
    EXPECT_EQ(methods(), kOpened + " Unmount Lock");
    expect_nothing_attached();
    mounted_at(mount_, 1);
    EXPECT_TRUE(open());
    EXPECT_TRUE(vermilion::lock_outside(*client_, at("none.madder")).locked); // nothing to do
    // A loop udisks shows on the file that holds no open file of it (where no lease is taken).
    fake_->add_loop(fake_udisks::bytes_of(file_));
    EXPECT_EQ(open().failure, ContainerFailure::AlreadyUnlocked);
    EXPECT_TRUE(vermilion::lock_outside(*client_, file_).locked);
    expect_nothing_attached();
}

// Unlocked outside, renamed while it was open and named as before since, udisks knowing it by the
// other name: it is found by its UUIDs, and never "locked" while it still stands (S3a-4). Another
// container is left alone.
TEST_F(ContainerOpenTest, AContainerThatUdisksKnowsByAnotherNameIsFoundAndLocked) {
    {
        OpenOutcome crashed = open();
        ASSERT_TRUE(crashed) << crashed.message;
        crashed.session->release();
    }
    const std::string loop = fake_udisks::kBlocks + "loop0";
    const std::string clear = fake_udisks::kBlocks + "dm_2d0";
    const std::string digits = file_.substr(file_.rfind('/') + 1, vermilion::kContainerDigits);
    const std::string uuid = digits + "-5b2d-4e8f-9a6c-1d2e3f405162";
    const std::string system = vermilion::container_fs_uuid(uuid);
    fake_->set_property(loop, "Loop", "BackingFile",
                        g_variant_new_bytestring(at("My project.madder").c_str()));
    fake_->set_property(loop, "Block", "IdUUID", g_variant_new_string(uuid.c_str()));
    fake_->set_property(clear, "Block", "IdUUID", g_variant_new_string(system.c_str()));
    EXPECT_TRUE(vermilion::lock_outside(*client_, at("9a8b7c6d.madder")).locked); // nothing of it
    EXPECT_TRUE(fake_->has(clear));
    EXPECT_EQ(open().failure, ContainerFailure::AlreadyUnlocked);
    EXPECT_TRUE(vermilion::lock_outside(*client_, file_).locked);
    EXPECT_FALSE(fake_->has(clear));
}

// Another program locks it between two reads of udisks: nothing is left to lock, no failure (R5-6).
TEST_F(ContainerOpenTest, AContainerLockedWhileItIsLookedForIsNoFailure) {
    {
        OpenOutcome crashed = open();
        ASSERT_TRUE(crashed) << crashed.message;
        crashed.session->release();
    }
    const std::string loop = fake_udisks::kBlocks + "loop0";
    const std::string clear = fake_udisks::kBlocks + "dm_2d0";
    const std::string digits = file_.substr(file_.rfind('/') + 1, vermilion::kContainerDigits);
    fake_->set_property(loop, "Loop", "BackingFile",
                        g_variant_new_bytestring(at("My project.madder").c_str()));
    fake_->set_property(loop, "Block", "IdUUID",
                        g_variant_new_string((digits + "-5b2d-4e8f-9a6c-1d2e3f405162").c_str()));
    fake_->before_next_read(clear, "IdUUID", [this, clear] { fake_->lose(clear); });
    const vermilion::LockReport report = vermilion::lock_outside(*client_, file_);
    EXPECT_TRUE(report.locked) << report.reason;
}

TEST_F(ContainerOpenTest, ALockWhileAProgramUsesTheProjectChangesNothing) {
    std::optional<OpenOutcome> opened = open();
    ASSERT_TRUE(*opened) << opened->message;
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy", "busy");
    const vermilion::LockReport busy = vermilion::lock_container(*opened->session);
    EXPECT_FALSE(busy.locked);
    EXPECT_EQ(busy.failure, ContainerFailure::Busy);
    EXPECT_EQ(busy.reason, vermilion::kUdisksBusyReason);
    EXPECT_EQ(opened->session->mount_point(), mount_);
    EXPECT_TRUE(fake_->has(fake_udisks::kBlocks + "dm_2d0"));
    EXPECT_GE(opened->session->fd(), 0);
    opened.reset(); // the session locks as it goes
    EXPECT_EQ(methods(), kOpened + " Unmount Unmount Lock");
    expect_nothing_attached();
}

TEST_F(ContainerOpenTest, ALockSaysWhenTheLoopStaysAttached) {
    for (const bool goes : {true, false}) {
        mounted_at(mount_, goes ? 0 : 1);
        std::optional<OpenOutcome> opened = open();
        ASSERT_TRUE(*opened) << opened->message;
        const std::string loop = opened->session->loop();
        // A loop the kernel keeps a moment after Lock (26.10), or keeps: udisks no longer lets
        // its owner detach it, as once its file was renamed.
        fake_->set_property(loop, "Loop", "Autoclear", g_variant_new_boolean(FALSE));
        fake_->fail_next("Loop.Delete", kNotAuthorized, "Not authorized to perform operation");
        if (goes) {
            fake_->before_next("Loop.Delete", [this, loop] { fake_->detach(loop); });
        }
        const vermilion::LockReport report = vermilion::lock_container(*opened->session);
        EXPECT_TRUE(report.locked);
        EXPECT_EQ(report.reason, goes ? "" : vermilion::kStillAttachedReason);
    }
    EXPECT_EQ(methods(), kOpened + " Unmount Lock Delete " + kOpened + " Unmount Lock Delete");
    EXPECT_FALSE(fake_->has(fake_udisks::kBlocks + "dm_2d1"));
}

// The root folder (the test's own) is compared with rules.owner, by default the real user (as the
// first test shows); another number stands for another user, without root to give the folder away.
TEST_F(ContainerOpenTest, AProjectWhoseRootIsAnotherUsersOpensReadOnly) {
    EXPECT_EQ(vermilion::OpenRules{}.owner, ::getuid());
    rules_.owner = ::getuid() + 1;
    const OpenOutcome opened = open();
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_TRUE(opened.session->facts().read_only);
}

} // namespace
