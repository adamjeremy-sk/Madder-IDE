// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of making a container and growing it, against the fake udisks and the real cryptsetup at a
// cheap cost: the order of the calls, every failure undone with the file removed, the recovery key
// that opens what was made, and a grow while open. They fail without cryptsetup.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <linux/magic.h>
#include <sys/prctl.h>
#include <unistd.h>

#include <cerrno>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "container_fixture.h"
#include "project/container_make.h"
#include "project/header_backup.h"
#include "project/project_open.h"
#include "project/recovery_key.h"

namespace {

using namespace container_test;
using ContainerMakeTest = ContainerTest;

TEST_F(ContainerMakeTest, MakesAnEncryptedProjectThatItsRecoveryKeyOpens) {
    rules_.find_tool = logging_tool();
    std::optional<MakeOutcome> made = make();
    ASSERT_TRUE(*made) << made->message;
    EXPECT_EQ(file_size(), kTestBytes);
    EXPECT_EQ(methods(), kMade);
    EXPECT_EQ(ran(), "luksFormat luksAddKey");
    EXPECT_EQ(
        fake_->calls()[3].arguments,
        "('ext4', {'auth.no_user_interaction': <true>, 'take-ownership': <true>, 'label': <'" +
            digits_ + "'>, 'uuid': <'" + vermilion::container_fs_uuid(uuid_) + "'>})");
    EXPECT_EQ(::prctl(PR_GET_DUMPABLE, 0, 0, 0, 0), 0);
    // The lease ended with the make: another program opens the file without waiting.
    const int other = ::open(file_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    EXPECT_GE(other, 0);
    ::close(other);
    EXPECT_EQ(made->recovery_key, vermilion::show_recovery_key(recovery_));
    const vermilion::ContainerSession& session = *made->session;
    EXPECT_EQ(session.mount_point(), mount_);
    EXPECT_EQ(session.facts().uuid, uuid_);
    // Its file system carries the UUID derived from the container's, by which gvfs names its notes
    // of the drive (never the container's own: two devices would claim one name).
    EXPECT_EQ(client_->id_uuid(session.cleartext()).value(), vermilion::container_fs_uuid(uuid_));
    EXPECT_NE(client_->id_uuid(session.cleartext()).value(), uuid_);
    // Named before LoopSetup: the loop shows the file's own name, and no part file is left.
    EXPECT_EQ(session.path(), file_);
    EXPECT_EQ(client_->backing_file(session.loop()).value(), file_);
    // Its header backup beside it: the whole header area, once both keys were in.
    EXPECT_EQ(names_in("made"),
              (std::vector<std::string>{"." + digits_ + ".madder.header", digits_ + ".madder"}));
    EXPECT_EQ(session.facts().header_backup, vermilion::HeaderBackup::Written);
    const std::string backup = text_of("made/." + digits_ + ".madder.header");
    EXPECT_EQ(backup.size(), vermilion::kHeaderAreaBytes);
    EXPECT_TRUE(backup == text_of("made/" + digits_ + ".madder").substr(0, backup.size()));
    EXPECT_EQ(mode_of("made/." + digits_ + ".madder.header"), 0600u);
    // Both keys at the cost given, the header kept; the project's name only inside.
    EXPECT_EQ(file_header(), session.facts().header);
    EXPECT_TRUE(vermilion::read_checked_header(session.fd(), rules_.floor, LuksSlots::Both, uuid_));
    EXPECT_EQ(vermilion::check_project(mount_).value().name, kName);
    for (const auto& call : fake_->calls()) {
        EXPECT_EQ(call.arguments.find(kName), std::string::npos) << call.method;
    }
    ASSERT_TRUE(vermilion::lock_container(*made->session).locked);
    made.reset();
    fake_->set_script({{recovery_}, mount_, "ext4"});
    mounted_at(1);
    const vermilion::OpenOutcome opened =
        vermilion::open_container(*client_, file_, ContainerKey::RecoveryKey,
                                  vermilion::show_recovery_key(recovery_), rules_);
    ASSERT_TRUE(opened) << opened.message;
    EXPECT_EQ(fake_->calls()[9].arguments, "('" + recovery_ + "', " + kNoAsk + ")");
}

TEST_F(ContainerMakeTest, ANameTakenEveryTimeIsLeftAsItWas) {
    make_file("made/" + digits_ + ".madder", "taken");
    const MakeOutcome made = make();
    EXPECT_EQ(made.message, "Could not make " + file_ + ": File exists");
    EXPECT_EQ(g_draws, 1 + vermilion::kMakeTries); // the recovery key, then a UUID each time
    EXPECT_EQ(text_of("made/" + digits_ + ".madder"), "taken");
    EXPECT_EQ(methods(), "");
}

class ContainerMakeFails;

struct MakeFailure {
    std::string name;
    std::function<void(ContainerMakeFails&)> arrange;
    ContainerFailure failure;
    std::string message;         // found in the message
    std::string methods;         // every udisks call, the undoing included
    std::string cryptsetup = ""; // every cryptsetup command
    bool needs_leases = false;
    // The file and its header backup stay only if it could not be locked again.
    std::size_t files_left = 0;
};

class ContainerMakeFails : public ContainerMakeTest,
                           public ::testing::WithParamInterface<MakeFailure> {
public:
    using ContainerMakeTest::cancel_at_end_;
    using ContainerMakeTest::digits_;
    using ContainerMakeTest::fake_;
    using ContainerMakeTest::file_;
    using ContainerMakeTest::logging_tool;
    using ContainerMakeTest::make_file;
    using ContainerMakeTest::make_folder;
    using ContainerMakeTest::mount_;
    using ContainerMakeTest::mounted_at;
    using ContainerMakeTest::name_;
    using ContainerMakeTest::password_;
    using ContainerMakeTest::rules_;
    using ContainerMakeTest::size_;
};

TEST_P(ContainerMakeFails, AndRemovesTheFileWithNothingLeftAttached) {
    if (GetParam().needs_leases && !leases_work()) {
        GTEST_SKIP() << "this file system gives no leases";
    }
    rules_.find_tool = logging_tool();
    GetParam().arrange(*this);
    const MakeOutcome made = make();
    ASSERT_FALSE(made);
    EXPECT_EQ(made.failure, GetParam().failure);
    EXPECT_NE(made.message.find(GetParam().message), std::string::npos) << made.message;
    EXPECT_EQ(made.message.find(kPassphrase), std::string::npos);
    EXPECT_EQ(made.message.find(kName), std::string::npos);
    EXPECT_EQ(made.recovery_key, "");
    EXPECT_EQ(methods(), GetParam().methods);
    EXPECT_EQ(ran(), GetParam().cryptsetup);
    EXPECT_EQ(names_in("made").size(), GetParam().files_left);
    expect_nothing_attached();
}

using Make = ContainerMakeFails;
const std::string kAtFormat = "LoopSetup Unlock SetAutoclear Format Lock";
const std::string kBoth = "luksFormat luksAddKey";
const std::string kOtherUuid = "0f3a7c1e-5b2d-4e8f-9a6c-1d2e3f405162";

INSTANTIATE_TEST_SUITE_P(
    Each, ContainerMakeFails,
    ::testing::ValuesIn(std::vector<MakeFailure>{
        {"Password", [](Make& t) { t.password_ = "fourteen chars"; }, ContainerFailure::Refused,
         vermilion::kPasswordRuleMessage, ""},
        {"ProjectName", [](Make& t) { t.name_ = " leading space"; }, ContainerFailure::Refused,
         "not a project name", ""},
        {"NoCryptsetup",
         [](Make& t) {
             t.rules_.find_tool = [] {
                 return vermilion::Result<vermilion::LuksTool>::err(
                     {vermilion::kNoCryptsetupReason});
             };
         },
         ContainerFailure::Refused, vermilion::kNoCryptsetupReason, ""},
        {"NoRandomBytes", [](Make& t) { t.rules_.sources = {}; }, ContainerFailure::Refused,
         vermilion::kNoRandomReason, ""},
        {"FatHoldsNoFileOf4GB",
         [](Make& t) {
             t.rules_.file_system = file_system_as<MSDOS_SUPER_MAGIC>;
             t.size_ = 4 * vermilion::kContainerGigabyte;
         },
         ContainerFailure::Refused, vermilion::kFatSizeReason, ""},
        {"CancelAfterTheFill", [](Make& t) { t.cancel_at_end_ = true; },
         ContainerFailure::Cancelled, vermilion::kContainerCancelledReason, ""},
        {"KeySlotUnderTheFloor", [](Make& t) { t.rules_.floor = {64, 4}; },
         ContainerFailure::Refused, "its key slot 0 is weaker than Vermilion's own", "",
         "luksFormat"},
        {"HeaderChangedAfterTheKeys",
         [](Make& t) { t.rules_.find_tool = t.logging_tool("luksUUID --uuid " + kOtherUuid); },
         ContainerFailure::Refused, "(a UUID Vermilion does not make)", "", kBoth},
        {"HeaderBackupNotWritten",
         [](Make& t) { t.make_folder("made/." + t.digits_ + ".madder.header"); },
         ContainerFailure::Refused,
         std::string(vermilion::kBackupNotWrittenReason) + ": " + g_strerror(EISDIR), "", kBoth,
         false, 1},
        {"NotAtTheScreen",
         [](Make& t) {
             t.fake_->fail_next("Manager.LoopSetup", "org.freedesktop.UDisks2.Error.NotAuthorized",
                                "x");
         },
         ContainerFailure::NotAuthorized, "a session at this computer's screen", "LoopSetup",
         kBoth},
        {"Format", [](Make& t) { t.fake_->fail_next("Block.Format", kFailed, "x"); },
         ContainerFailure::Refused, "Format failed", kAtFormat, kBoth},
        {"AnotherProgramDuringTheAttach",
         [](Make& t) {
             t.fake_->before_next("Manager.LoopSetup", [&t] {
                 EXPECT_EQ(::open(t.file_.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC), -1);
             });
         },
         ContainerFailure::Refused, vermilion::kOtherProgramReason, kAtFormat, kBoth, true},
        {"MountCheck", [](Make& t) { t.mounted_at(0, t.mount_ + "x"); }, ContainerFailure::Refused,
         vermilion::kMountReason, kMade + " Unmount Lock", kBoth},
        {"Project", [](Make& t) { t.make_file("media/person/" + t.digits_ + "/.vermilion", ""); },
         ContainerFailure::Refused, ".vermilion", kMade + " Unmount Lock", kBoth},
        {"RenamedAwayAndReplaced",
         [](Make& t) {
             t.fake_->before_next("Block.Format", [&t] {
                 std::filesystem::rename(t.file_, t.file_ + ".old");
                 t.make_file("made/" + t.digits_ + ".madder", "another file");
             });
             t.fake_->fail_next("Block.Format", kFailed, "x");
         },
         ContainerFailure::Refused, "Format failed", kAtFormat, kBoth, false, 2},
        {"NotLockedAgain",
         [](Make& t) {
             t.mounted_at(0, t.mount_ + "x");
             t.fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.DeviceBusy",
                                "busy");
         },
         ContainerFailure::Refused,
         "; it could not be locked again: ", kMade + " Unmount Unmount Lock", kBoth, false, 2},
    }),
    [](const ::testing::TestParamInfo<MakeFailure>& info) { return info.param.name; });

TEST_F(ContainerMakeTest, GrowsWhileOpen) {
    std::optional<vermilion::OpenOutcome> opened = open_sparse();
    ASSERT_TRUE(*opened) << opened->message;
    vermilion::ContainerSession& session = *opened->session;
    const std::string before = methods() + " ";
    std::vector<std::uint64_t> told;
    const auto progress = [&told](std::uint64_t done, std::uint64_t) { told.push_back(done); };
    const ChangeOutcome grown =
        grow_container(session, kTestBytes + 4 * kMiB, kPassphrase, rules_, progress);
    ASSERT_TRUE(grown) << grown.message;
    EXPECT_EQ(file_size(), kTestBytes + 4 * kMiB);
    EXPECT_EQ(told, std::vector<std::uint64_t>{4 * kMiB});
    ASSERT_EQ(methods(), before + "Resize Resize");
    const auto calls = fake_->calls();
    EXPECT_EQ(calls[5].object, session.loop());
    EXPECT_EQ(calls[5].arguments,
              "(0, {'auth.no_user_interaction': <true>, 'passphrase': <'" + kPassphrase + "'>})");
    EXPECT_EQ(calls[6].object, session.cleartext());
    EXPECT_EQ(calls[6].arguments, "(0, " + kNoAsk + ")");
    // A wrong password keeps the new bytes, and growing again to that size only finishes the work.
    fake_->fail_next("Encrypted.Resize", kFailed,
                     "Error resizing encrypted device /dev/dm-0: Failed to activate device: "
                     "Incorrect passphrase.");
    const ChangeOutcome wrong = grow_container(session, kTestBytes + 8 * kMiB, "wrong", rules_);
    EXPECT_EQ(wrong.failure, ContainerFailure::WrongKey);
    EXPECT_EQ(wrong.message, "Could not grow " + file_ + ": " + vermilion::kLuksWrongKeyReason);
    told.clear();
    EXPECT_TRUE(grow_container(session, kTestBytes + 8 * kMiB, kPassphrase, rules_, progress));
    EXPECT_TRUE(told.empty());
    EXPECT_EQ(file_size(), kTestBytes + 8 * kMiB);
    EXPECT_EQ(methods(), before + "Resize Resize Resize Resize Resize");
}

TEST_F(ContainerMakeTest, AGrowStopsAtCancelAtFatsLimitAndAtAChangedHeader) {
    std::optional<vermilion::OpenOutcome> opened = open_sparse();
    ASSERT_TRUE(*opened) << opened->message;
    vermilion::ContainerSession& session = *opened->session;
    const std::string before = methods();
    const std::uint64_t bigger = kTestBytes + 4 * kMiB;
    cancel_ = true;
    const ChangeOutcome cancelled =
        grow_container(session, bigger, kPassphrase, rules_, {}, &cancel_);
    EXPECT_EQ(cancelled.failure, ContainerFailure::Cancelled);
    EXPECT_EQ(file_size(), kTestBytes);
    // FAT holds no file of 4 GiB; one block less passes to the room check and the fill (Cancel).
    vermilion::OpenRules fat = rules_;
    fat.file_system = file_system_as<MSDOS_SUPER_MAGIC>;
    const std::uint64_t four = 4 * vermilion::kContainerGigabyte;
    EXPECT_NE(
        grow_container(session, four, kPassphrase, fat).message.find(vermilion::kFatSizeReason),
        std::string::npos);
    EXPECT_EQ(grow_container(session, four - 4096, kPassphrase, fat, {}, &cancel_)
                  .message.find(vermilion::kFatSizeReason),
              std::string::npos);
    EXPECT_EQ(file_size(), kTestBytes);
    EXPECT_EQ(methods(), before);
    // The header written while udisks resizes is seen after it; from then on, before it.
    fake_->before_next("Encrypted.Resize",
                       [&session] { EXPECT_EQ(::pwrite(session.fd(), "x", 1, 20000), 1); });
    const std::string changed = "Could not grow " + file_ + ": " + vermilion::kHeaderChangedReason;
    EXPECT_EQ(grow_container(session, bigger, kPassphrase, rules_).message, changed);
    EXPECT_EQ(grow_container(session, bigger, kPassphrase, rules_).message, changed);
    EXPECT_EQ(methods(), before + " Resize");
    ASSERT_TRUE(vermilion::lock_container(session).locked);
    EXPECT_EQ(grow_container(session, bigger, kPassphrase, rules_).message,
              "Could not grow " + file_ + ": " + vermilion::kNotOpenReason);
}

TEST_F(ContainerMakeTest, NothingIsDoneWhileGDBusPrintsItsMessages) {
    std::optional<vermilion::OpenOutcome> opened = open_sparse();
    ASSERT_TRUE(*opened) << opened->message;
    g_setenv("G_DBUS_DEBUG", "call,message", TRUE);
    const MakeOutcome made = make();
    const vermilion::OpenOutcome again =
        vermilion::open_container(*client_, file_, ContainerKey::Password, kPassphrase, rules_);
    const ChangeOutcome grown =
        grow_container(*opened->session, size_ + 4 * kMiB, kPassphrase, rules_);
    g_unsetenv("G_DBUS_DEBUG");
    EXPECT_EQ(made.message, "Could not make " + at("made") + ": " + vermilion::kDbusDebugReason);
    EXPECT_EQ(again.message, "Could not open " + file_ + ": " + vermilion::kDbusDebugReason);
    EXPECT_EQ(grown.message, "Could not grow " + file_ + ": " + vermilion::kDbusDebugReason);
    EXPECT_EQ(methods(), "LoopSetup Unlock SetAutoclear SetLabel Mount"); // the first open's
    // The first open's container and the header backup it wrote.
    EXPECT_EQ(names_in("made"),
              (std::vector<std::string>{"." + digits_ + ".madder.header", digits_ + ".madder"}));
    EXPECT_EQ(file_size(), size_);
}

TEST(ContainerMakeRules, TheOfferToGrowAndTheDefaults) {
    struct Case {
        std::uint64_t free_bytes, size;
        bool offer;
    };
    for (const Case& c :
         std::vector<Case>{{99, 1000, true}, {100, 1000, false}, {0, 9, false}, {0, 10, true}}) {
        EXPECT_EQ(vermilion::should_offer_to_grow(c.free_bytes, c.size), c.offer) << c.free_bytes;
    }
    const vermilion::KeyRules rules;
    EXPECT_EQ(rules.cost.memory_kib, vermilion::kContainerCost.memory_kib);
    EXPECT_EQ(rules.cost.time, vermilion::kContainerCost.time);
    EXPECT_EQ(rules.cost.parallel, vermilion::kContainerCost.parallel);
    EXPECT_EQ(rules.floor.memory_kib, vermilion::kLuksFloor.memory_kib);
    EXPECT_EQ(rules.floor.time, vermilion::kLuksFloor.time);
    EXPECT_EQ(rules.least_bytes, vermilion::kContainerLeastBytes);
    EXPECT_TRUE(rules.find_tool());
    EXPECT_EQ(vermilion::kMakeTries, 5);
}

} // namespace
