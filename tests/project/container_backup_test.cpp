// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the header backup at the open and at a change of the keys, on headers the real
// cryptsetup made: a backup written where there is none, a damaged or older header put right from
// it, a newer header kept and backed up, every backup that is not the container's own left out,
// and a change cut at each of its stages ending with the old or the new password. They fail
// without cryptsetup.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <unistd.h>

#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "container_backup_fixture.h"
#include "luks_fixture.h"
#include "project/container_backup.h"
#include "project/container_keys.h"

namespace {

using container_test::BackupTest;
using container_test::ContainerFailure;
using container_test::ContainerKey;
using container_test::kNewPassword;
using container_test::kPassphrase;
using container_test::kTestBytes;
using vermilion::ChangeOutcome;
using vermilion::HeaderBackup;
using vermilion::KeyStage;

class ContainerBackupTest : public BackupTest {
protected:
    // A new container, made and opened with kPassphrase as open_sparse() does (its backup written
    // by that open), whose password is then changed to kNewPassword with the change cut at
    // `stage` (when `written` bytes are in, in AreaWriting). The session is then locked.
    ChangeOutcome change_cut_at(KeyStage stage, std::uint64_t written = 0) {
        for (const std::string& left : {file_, at(backup_name()), at(backup_name() + ".part")}) {
            std::filesystem::remove(left);
        }
        std::optional<vermilion::OpenOutcome> opened;
        mounted_at(unlocked_);
        opened.emplace(open_sparse());
        EXPECT_TRUE(*opened) << opened->message;
        if (!*opened) {
            return {};
        }
        ++unlocked_;
        old_ = area();
        rules_.cut = [stage, written](KeyStage now, std::uint64_t in) {
            return now == stage && in == written;
        };
        ChangeOutcome changed =
            vermilion::change_password(*opened->session, kPassphrase, kNewPassword, rules_);
        rules_.cut = {};
        return changed;
    }
    std::string changing() const { return "Could not change the password of " + file_ + ": "; }
    std::string old_; // the area before the change
};

// 4a: no backup. A header that passes gets one, and the next open keeps it.
TEST_F(ContainerBackupTest, AContainerWithoutABackupGetsOneFromAHeaderThatPasses) {
    make_areas();
    {
        const vermilion::OpenOutcome opened = open();
        ASSERT_TRUE(opened) << opened.message;
        EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Written);
        EXPECT_FALSE(opened.session->facts().header_restored);
        EXPECT_TRUE(backup() == changed_);
        EXPECT_EQ(mode_of(backup_name()), 0600u);
    }
    const ino_t written = backup_inode();
    const vermilion::OpenOutcome opened = open();
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Kept);
    EXPECT_FALSE(opened.session->facts().header_restored);
    EXPECT_EQ(backup_inode(), written);
}

// 4a: a backup that cannot be written (here a folder has its name) never stops the open.
TEST_F(ContainerBackupTest, ABackupThatCannotBeWrittenIsMissingAndTheOpenGoesOn) {
    make_areas();
    make_folder(backup_name());
    const vermilion::OpenOutcome opened = open();
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Missing);
    EXPECT_TRUE(std::filesystem::is_directory(at(backup_name())));
}

// 4a and 4c: a header that fails gets no backup, and is refused as before.
TEST_F(ContainerBackupTest, AHeaderThatFailsWithoutABackupOfItsOwnIsRefusedAsBefore) {
    make_areas();
    const std::string torn = changed_.substr(0, kCopyBytes) + made_.substr(kCopyBytes);
    put_area(torn);
    const std::string refused =
        "Could not open " + file_ + ": " + vermilion::kLuksCopiesDifferReason;
    EXPECT_EQ(open().message, refused);
    EXPECT_FALSE(std::filesystem::exists(at(backup_name())));
    // 4c: a backup that fails its own check is never written in.
    put_backup(luks_fixture::with_field(changed_, luks_fixture::kSubsystemAt, "x"));
    EXPECT_EQ(open().message, refused);
    EXPECT_TRUE(area() == torn);
    EXPECT_EQ(methods(), "");
    // With a header that passes, such a backup is replaced from it.
    put_area(changed_);
    const vermilion::OpenOutcome opened = open();
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Written);
    EXPECT_TRUE(backup() == changed_);
}

// 4b: a change cut short in cryptsetup's writes, or a header wiped: the backup is written in.
TEST_F(ContainerBackupTest, ADamagedHeaderIsPutRightFromItsBackup) {
    make_areas();
    const std::string zeros(vermilion::kLuksHeaderBytes, '\0');
    for (const std::string& damaged :
         {changed_.substr(0, kCopyBytes) + made_.substr(kCopyBytes),
          made_.substr(0, kCopyBytes) + changed_.substr(kCopyBytes, kCopyBytes) +
              made_.substr(2 * kCopyBytes),
          zeros + changed_.substr(zeros.size())}) {
        put_area(damaged);
        put_backup(changed_);
        {
            const vermilion::OpenOutcome opened = open();
            ASSERT_TRUE(opened) << opened.message;
            EXPECT_TRUE(opened.session->facts().header_restored);
            EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Kept);
            EXPECT_TRUE(opened.session->facts().header == changed_.substr(0, zeros.size()));
        }
        EXPECT_TRUE(area() == changed_);
        EXPECT_TRUE(opens(kNewPassword));
        EXPECT_FALSE(opens(kPassphrase));
    }
}

// 4b: a change cut short after the backup took the new header: the newer backup is written in.
TEST_F(ContainerBackupTest, AnOlderHeaderIsPutRightFromANewerBackup) {
    make_areas();
    put_area(made_);
    put_backup(changed_);
    {
        const vermilion::OpenOutcome opened = open();
        ASSERT_TRUE(opened) << opened.message;
        EXPECT_TRUE(opened.session->facts().header_restored);
    }
    EXPECT_TRUE(area() == changed_);
    EXPECT_TRUE(opens(kNewPassword));
    // A backup holding the recovery key's slot alone counts too: a reset cut short.
    const int fd = ::open(file_.c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_EQ(vermilion::LuksTool::find().value().kill_password(fd, recovery_).reason, "");
    ::close(fd);
    const std::string killed = area();
    put_area(changed_);
    put_backup(killed);
    EXPECT_EQ(open().message, "Could not open " + file_ + ": " + vermilion::kResetCutShortReason);
    EXPECT_TRUE(area() == killed);
    const vermilion::OpenOutcome opened =
        open(vermilion::show_recovery_key(recovery_), ContainerKey::RecoveryKey);
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_TRUE(opened.session->facts().needs_new_password);
    EXPECT_FALSE(opened.session->facts().header_restored); // put right by the open before
}

// 4b: a newer header (a change made by hand with cryptsetup) is never put back to the backup's.
TEST_F(ContainerBackupTest, ANewerHeaderIsKeptAndBackedUp) {
    make_areas();
    put_area(changed_);
    put_backup(made_);
    const vermilion::OpenOutcome opened = open();
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_FALSE(opened.session->facts().header_restored);
    EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Written);
    EXPECT_TRUE(area() == changed_);
    EXPECT_TRUE(backup() == changed_);
}

// 4b: a change made by hand with cryptsetup and cut short leaves one copy newer than the backup:
// the older backup is never written over it, and nothing is changed.
TEST_F(ContainerBackupTest, AnOlderBackupIsNeverWrittenOverAHeaderNewerInOneCopy) {
    make_areas();
    const std::string cut = changed_.substr(0, kCopyBytes) + made_.substr(kCopyBytes);
    put_area(cut);
    put_backup(made_);
    EXPECT_EQ(open().message,
              "Could not open " + file_ + ": " + vermilion::kHeaderNewerThanBackupReason);
    EXPECT_TRUE(area() == cut);
    EXPECT_TRUE(backup() == made_);
}

// 4b: the same header with other key slot bytes is a write of the area cut short: put right.
TEST_F(ContainerBackupTest, TheSameHeaderOverOtherKeySlotBytesIsPutRight) {
    make_areas();
    std::string torn = changed_;
    torn.replace(kAreaBytes / 2, 4096, std::string(4096, '\x5a'));
    torn.replace(2 * kCopyBytes, 4096, std::string(4096, '\x5a'));
    put_area(torn);
    put_backup(changed_);
    const vermilion::OpenOutcome opened = open();
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_TRUE(opened.session->facts().header_restored);
    EXPECT_TRUE(area() == changed_);
}

// 4b: as new as each other, both passing, but other headers: nothing tells which is right.
TEST_F(ContainerBackupTest, HeadersAsNewAsEachOtherThatDifferAreRefused) {
    make_areas();
    const std::string other_salt =
        luks_fixture::with_field(changed_, luks_fixture::kSaltAt, std::string(64, '\x33'), 0);
    ASSERT_TRUE(vermilion::check_luks_header(other_salt, rules_.floor, vermilion::LuksSlots::Both));
    put_backup(other_salt);
    const ino_t kept = backup_inode();
    EXPECT_EQ(open().message,
              "Could not open " + file_ + ": " + vermilion::kHeaderBackupDiffersReason);
    EXPECT_TRUE(area() == changed_);
    EXPECT_EQ(backup_inode(), kept);
    EXPECT_TRUE(backup() == other_salt);
    EXPECT_EQ(methods(), "");
}

// Another container's backup (another UUID, the same UUID with another volume key, or the same
// volume key under another UUID with the same digits), or one beside a file its digits do not
// name, is never written in, however new; a header that passes replaces it.
TEST_F(ContainerBackupTest, OnlyTheContainersOwnBackupIsWrittenIn) {
    make_areas();
    const vermilion::LuksTool tool = vermilion::LuksTool::find().value();
    const auto newest = [](const std::string& bytes) {
        return luks_fixture::with_field(bytes, luks_fixture::kSeqidAt,
                                        luks_fixture::big_endian(99));
    };
    const auto made_with = [&](const std::string& uuid) {
        const int fd = ::open(at("other").c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
        EXPECT_EQ(::ftruncate(fd, kTestBytes), 0);
        if (uuid.empty()) { // this container's area under another UUID with its digits
            const std::string area = luks_fixture::with_field(
                changed_, luks_fixture::kUuidAt, digits_ + "-0000-4000-8000-000000000000");
            EXPECT_EQ(::pwrite(fd, area.data(), area.size(), 0), static_cast<ssize_t>(area.size()));
        } else {
            EXPECT_EQ(tool.format(fd, uuid, kNewPassword, rules_.cost).reason, "");
            EXPECT_EQ(tool.add_key(fd, 1, kNewPassword, recovery_, rules_.cost).reason, "");
        }
        std::string bytes = vermilion::read_header_area(fd).value();
        ::close(fd);
        return newest(bytes);
    };
    const std::string torn = changed_.substr(0, kCopyBytes) + made_.substr(kCopyBytes);
    const auto refused = [this] {
        return "Could not open " + file_ + ": " + vermilion::kLuksCopiesDifferReason;
    };
    for (const std::string& uuid :
         {std::string("0f3a7c1e-5b2d-4e8f-9a6c-1d2e3f405162"), uuid_, std::string()}) {
        const std::string other = made_with(uuid);
        ASSERT_TRUE(vermilion::check_luks_header(other, rules_.floor, vermilion::LuksSlots::Both));
        put_area(torn);
        put_backup(other);
        EXPECT_EQ(open().message, refused()) << uuid;
        EXPECT_TRUE(area() == torn);
        EXPECT_TRUE(backup() == other);
        put_area(changed_);
        {
            const vermilion::OpenOutcome opened = open();
            ASSERT_TRUE(opened) << opened.message;
            EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Written);
        }
        EXPECT_TRUE(backup() == changed_);
        std::filesystem::remove(at(backup_name()));
    }
    // The file renamed: the backup beside it under the new name names other digits.
    file_ = at("made/renamed.madder");
    std::filesystem::rename(at("made/" + digits_ + ".madder"), file_);
    put_area(torn);
    make_file("made/.renamed.madder.header", changed_);
    ASSERT_EQ(::chmod(at("made/.renamed.madder.header").c_str(), 0600), 0);
    EXPECT_EQ(open().message, refused());
    EXPECT_TRUE(contents("made/renamed.madder").substr(0, kAreaBytes) == torn);
}

// A change cut before its part file took the backup's place: the container and its backup are as
// they were, and the old password opens it; the part left behind goes at the next change.
TEST_F(ContainerBackupTest, AChangeCutBeforeTheRenameLeavesTheOldPassword) {
    for (const KeyStage stage : {KeyStage::PartWritten, KeyStage::CommandDone}) {
        const ChangeOutcome changed = change_cut_at(stage);
        EXPECT_EQ(changed.message, changing() + vermilion::kStoppedAtCutReason);
        EXPECT_TRUE(std::filesystem::exists(at(backup_name() + ".part")));
        EXPECT_TRUE(area() == old_);
        EXPECT_TRUE(backup() == old_);
        {
            const vermilion::OpenOutcome opened = open(kPassphrase);
            ASSERT_TRUE(opened) << opened.message;
            EXPECT_FALSE(opened.session->facts().header_restored);
            EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Kept);
        }
        EXPECT_TRUE(opens(kPassphrase));
        EXPECT_FALSE(opens(kNewPassword));
    }
    vermilion::OpenOutcome opened = open(kPassphrase);
    ASSERT_TRUE(opened) << opened.message;
    const ChangeOutcome changed =
        vermilion::change_password(*opened.session, kPassphrase, kNewPassword, rules_);
    ASSERT_TRUE(changed) << changed.message;
    EXPECT_EQ(opened.session->facts().header_backup, HeaderBackup::Written);
    EXPECT_TRUE(backup() == area());
    EXPECT_TRUE(opened.session->facts().header == area().substr(0, vermilion::kLuksHeaderBytes));
    EXPECT_EQ(names_in("made"),
              (std::vector<std::string>{"." + digits_ + ".madder.header", digits_ + ".madder"}));
}

// A change cut once the backup holds it, before or halfway through the container's write: the
// next open finishes it, and the new password opens the container.
TEST_F(ContainerBackupTest, AChangeCutAfterTheRenameEndsWithTheNewPassword) {
    for (const KeyStage stage : {KeyStage::Renamed, KeyStage::AreaWriting}) {
        const bool renamed = stage == KeyStage::Renamed;
        const ChangeOutcome changed = change_cut_at(stage, renamed ? 0 : kAreaBytes / 2);
        EXPECT_EQ(changed.message,
                  changing() + vermilion::kStoppedAtCutReason +
                      (renamed ? "" : std::string("; ") + vermilion::kFinishedAtOpenReason));
        EXPECT_FALSE(std::filesystem::exists(at(backup_name() + ".part")));
        EXPECT_FALSE(backup() == old_);
        EXPECT_EQ(area() == old_, renamed);
        {
            const vermilion::OpenOutcome opened = open(kNewPassword);
            ASSERT_TRUE(opened) << opened.message;
            // Halfway, every byte that differs is in: the key slots lie in the area's first MiB.
            EXPECT_EQ(opened.session->facts().header_restored, renamed);
        }
        EXPECT_TRUE(area() == backup());
        EXPECT_TRUE(opens(kNewPassword));
        EXPECT_FALSE(opens(kPassphrase));
    }
}

// A reset cut after its first command took the backup's place: the next open leaves the recovery
// key's slot alone, which then finishes the reset.
TEST_F(ContainerBackupTest, AResetCutAfterItsFirstRenameIsFinishedWithTheRecoveryKey) {
    const std::string typed = vermilion::show_recovery_key(recovery_);
    {
        std::optional<vermilion::OpenOutcome> opened;
        opened.emplace(open_sparse());
        ASSERT_TRUE(*opened) << opened->message;
        ++unlocked_;
        rules_.cut = [](KeyStage stage, std::uint64_t) { return stage == KeyStage::Renamed; };
        const ChangeOutcome reset =
            vermilion::reset_password(*opened->session, typed, kNewPassword, rules_);
        EXPECT_EQ(reset.message, "Could not reset the password of " + file_ + ": " +
                                     vermilion::kStoppedAtCutReason);
        rules_.cut = {};
    }
    EXPECT_EQ(open(kPassphrase).message,
              "Could not open " + file_ + ": " + vermilion::kResetCutShortReason);
    EXPECT_TRUE(area() == backup());
    vermilion::OpenOutcome opened = open(typed, ContainerKey::RecoveryKey);
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_TRUE(opened.session->facts().needs_new_password);
    const ChangeOutcome reset =
        vermilion::reset_password(*opened.session, typed, kNewPassword, rules_);
    ASSERT_TRUE(reset) << reset.message;
    EXPECT_TRUE(opens(kNewPassword));
    EXPECT_TRUE(area() == backup());
}

// A change that fails before the rename leaves no part, and the container and its backup as they
// were: a part file that cannot be made, a wrong password, a copy the check refuses.
TEST_F(ContainerBackupTest, AChangeThatFailsBeforeTheRenameLeavesNothingChanged) {
    rules_.find_tool = logging_tool("luksUUID --uuid 0f3a7c1e-5b2d-4e8f-9a6c-1d2e3f405162");
    std::optional<vermilion::OpenOutcome> opened;
    opened.emplace(open_sparse());
    ASSERT_TRUE(*opened) << opened->message;
    vermilion::ContainerSession& session = *opened->session;
    const std::string before = area();
    make_folder(backup_name() + ".part");
    EXPECT_EQ(vermilion::change_password(session, kPassphrase, kNewPassword, rules_).message,
              changing() + vermilion::kBackupNotWrittenReason + ": " + g_strerror(EEXIST));
    std::filesystem::remove(at(backup_name() + ".part"));
    const ChangeOutcome wrong =
        vermilion::change_password(session, "a wrong password, 15+", kNewPassword, rules_);
    EXPECT_EQ(wrong.failure, ContainerFailure::WrongKey);
    EXPECT_TRUE(area() == before);
    EXPECT_TRUE(backup() == before);
    EXPECT_EQ(names_in("made"),
              (std::vector<std::string>{"." + digits_ + ".madder.header", digits_ + ".madder"}));
    // The reset's second command leaves another UUID in the copy: refused, the first one kept.
    const ChangeOutcome reset = vermilion::reset_password(
        session, vermilion::show_recovery_key(recovery_), kNewPassword, rules_);
    EXPECT_EQ(reset.message, "Could not reset the password of " + file_ + ": " +
                                 vermilion::luks_not_ours_reason("a UUID Vermilion does not make"));
    EXPECT_EQ(ran(), "luksChangeKey luksKillSlot luksAddKey");
    EXPECT_TRUE(session.facts().needs_new_password);
    EXPECT_TRUE(area() == backup());
    EXPECT_TRUE(
        vermilion::check_luks_header(area(), rules_.floor, vermilion::LuksSlots::RecoveryOnly));
    EXPECT_FALSE(std::filesystem::exists(at(backup_name() + ".part")));
}

} // namespace
