// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the secure lock on the main loop, against the fake udisks with fake finders and enders:
// the holders ended then the lock, the session's core and an IDE that answered never ended, an IDE
// that did not answer ended only while the drive stays busy, a lock that waits for holders it
// cannot end, the crash note written before the unmount, and the real times.

#include "apps/madder-guard/secure_lock.h"

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <string>
#include <vector>

#include "lock_fixture.h"
#include "project/guard_settings.h"
#include "test_loop.h"

namespace {

using guard_test::fake_scan;
using guard_test::fake_user;
using madder::LockReason;
using madder::SecureLockReport;
using madder::SecureLockStage;
using Strings = std::vector<std::string>;

const std::string kBusy = "org.freedesktop.UDisks2.Error.DeviceBusy";
// How udisks refuses a Lock of a device still in use (udiskslinuxencrypted.c): with Failed, not
// with DeviceBusy.
const std::string kFailed = "org.freedesktop.UDisks2.Error.Failed";
const std::string kBusyLock =
    "Error locking /dev/dm-0 (/dev/loop0): Failed to deactivate device: Device or resource busy";

std::vector<SecureLockStage> stages_of(const std::vector<SecureLockReport>& reports) {
    std::vector<SecureLockStage> stages;
    for (const SecureLockReport& report : reports) {
        stages.push_back(report.stage);
    }
    return stages;
}

bool is_pending(const SecureLockReport& report) {
    return report.stage == SecureLockStage::Pending;
}

// A descriptor standing in for the IDE's pidfd: the fake ender never uses it.
struct StandIn {
    StandIn() : fd(::open("/dev/null", O_RDONLY | O_CLOEXEC)) {}
    ~StandIn() { ::close(fd); }
    const int fd;
};

class SecureLockTest : public guard_test::LockTest {};

TEST_F(SecureLockTest, EndsTheDrivesUsersThenUnmountsLocksAndDetaches) {
    tools_->set_scans({fake_scan({fake_user(4000001, "make")}), fake_scan({})});
    const auto lock = lock_of(request());
    const auto reports = run(*lock);
    using Stage = SecureLockStage;
    EXPECT_EQ(stages_of(reports),
              (std::vector<Stage>{Stage::Locked, Stage::Cleaned, Stage::Cleaned}));
    EXPECT_TRUE(reports.back().locked);
    EXPECT_TRUE(reports.back().done);
    EXPECT_EQ(reports.back().message, "");
    EXPECT_EQ(reports.back().ended, Strings{"make"});
    EXPECT_EQ(tools_->ended(), (std::vector<std::vector<pid_t>>{{4000001}}));
    EXPECT_EQ(tools_->graces(), std::vector<int>{madder::kEndGraceMs});
    ASSERT_FALSE(tools_->scanned().empty());
    EXPECT_EQ(tools_->scanned().front(), std::vector<dev_t>{makedev(252, 0)});
    EXPECT_EQ(calls_on(container_.cleartext), Strings{"Filesystem.Unmount"});
    EXPECT_EQ(calls_on(container_.loop), (Strings{"Encrypted.Lock", "Loop.Delete"}));
    EXPECT_TRUE(tools_->ide_endings().empty());
}

TEST_F(SecureLockTest, GivesProgramsTheGraceOfItsReason) {
    const std::pair<LockReason, int> cases[] = {{LockReason::Idle, madder::kEndGraceMs},
                                                {LockReason::Logout, madder::kEndGraceMs},
                                                {LockReason::Crash, madder::kEndGraceMs},
                                                {LockReason::WorkLimit, madder::kEndGraceMs},
                                                {LockReason::LoginCheck, madder::kEndGraceMs},
                                                {LockReason::Sleep, madder::kSleepEndGraceMs},
                                                {LockReason::Shutdown, madder::kSleepEndGraceMs}};
    for (const auto& [reason, grace] : cases) {
        EXPECT_EQ(madder::end_grace_ms(reason), grace);
    }
    tools_->set_scans({fake_scan({fake_user(4000001, "make")}), fake_scan({})});
    const auto lock = lock_of(request(LockReason::Sleep));
    run(*lock);
    EXPECT_EQ(tools_->graces(), std::vector<int>{madder::kSleepEndGraceMs});
}

TEST_F(SecureLockTest, NeverEndsTheSessionsCoreNorAnIdeThatAnsweredAndWaitsForThem) {
    auto held = request();
    const StandIn pidfd;
    held.ide = ide_process(4000002, pidfd.fd, true); // never used: the IDE answered
    held.core.leaders = {4000003};
    const auto holders = fake_scan({fake_user(4000003, "leader"), fake_user(4000004, "gnome-shell"),
                                    fake_user(4000002, "madder"), fake_user(4000005, "bash")});
    tools_->set_scans(
        {holders, fake_scan({fake_user(4000003, "leader"), fake_user(4000004, "gnome-shell"),
                             fake_user(4000002, "madder")})});
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    const auto lock = lock_of(held);
    const auto waiting = run(*lock, is_pending);
    ASSERT_FALSE(waiting.empty());
    const SecureLockReport& pending = waiting.back();
    EXPECT_EQ(pending.causes, madder::kHeldByCore | madder::kHeldByStubborn);
    EXPECT_FALSE(pending.locked);
    EXPECT_NE(pending.message.find("not locked yet"), std::string::npos) << pending.message;
    EXPECT_NE(pending.message.find("(leader, gnome-shell)"), std::string::npos) << pending.message;
    for (const auto& pids : tools_->ended()) {
        EXPECT_EQ(pids, std::vector<pid_t>{4000005}); // only bash
    }
    EXPECT_TRUE(tools_->ide_endings().empty());
    EXPECT_EQ(calls_on(container_.cleartext),
              (Strings{"Filesystem.Unmount", "Filesystem.Unmount force"}));
    guard_test::iterate_for(300); // looks go on; no Lock while they hold it
    EXPECT_EQ(calls_on(container_.loop), Strings{});
    tools_->set_scans({fake_scan({})});
    EXPECT_TRUE(guard_test::iterate_until([&] { return lock->report().locked; }, 5000));
    EXPECT_EQ(calls_on(container_.loop), (Strings{"Encrypted.Lock", "Loop.Delete"}));
}

TEST_F(SecureLockTest, LeavesAnIdeThatDidNotAnswerWhenTheDriveIsNotBusy) {
    auto silent = request();
    const StandIn pidfd;
    silent.ide = ide_process(4000002, pidfd.fd, false);
    const auto lock = lock_of(silent);
    EXPECT_TRUE(run(*lock).back().locked);
    EXPECT_TRUE(tools_->ide_endings().empty());
}

TEST_F(SecureLockTest, EndsAnIdeThatDidNotAnswerWhileTheDriveStaysBusy) {
    auto silent = request();
    const StandIn pidfd;
    silent.ide = ide_process(4000002, pidfd.fd, false);
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    const auto lock = lock_of(silent);
    EXPECT_TRUE(run(*lock).back().locked);
    EXPECT_EQ(tools_->ide_endings(), std::vector<int>{madder::kEndGraceMs});
    EXPECT_EQ(calls_on(container_.cleartext),
              (Strings{"Filesystem.Unmount", "Filesystem.Unmount"}));
}

TEST_F(SecureLockTest, WaitsForAProgramOfAnotherAccount) {
    tools_->set_scans({fake_scan({}, 1)});
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    const auto lock = lock_of(request());
    const auto waiting = run(*lock, is_pending);
    ASSERT_FALSE(waiting.empty());
    EXPECT_EQ(waiting.back().causes, madder::kHeldByOtherAccount);
    EXPECT_NE(waiting.back().message.find("another account"), std::string::npos);
    guard_test::iterate_for(200);
    EXPECT_EQ(calls_on(container_.loop), Strings{});
    tools_->set_scans({fake_scan({})});
    EXPECT_TRUE(guard_test::iterate_until([&] { return lock->report().done; }, 5000));
    EXPECT_TRUE(lock->report().locked);
}

TEST_F(SecureLockTest, TriesLockOnceMoreThenWaitsForAProgramItCannotSee) {
    tools_->set_scans({fake_scan({}, 0, 3)});
    fake_->fail_next("Encrypted.Lock", kFailed, kBusyLock);
    fake_->fail_next("Encrypted.Lock", kFailed, kBusyLock);
    const auto lock = lock_of(request());
    const auto waiting = run(*lock, is_pending);
    ASSERT_FALSE(waiting.empty());
    EXPECT_EQ(waiting.back().causes, madder::kHeldUnseen);
    EXPECT_NE(waiting.back().message.find("cannot see"), std::string::npos);
    EXPECT_EQ(calls_on(container_.loop), (Strings{"Encrypted.Lock", "Encrypted.Lock"}));
    guard_test::iterate_for(300); // nothing it cannot see has ended: no Lock
    EXPECT_EQ(calls_on(container_.loop).size(), 2u);
    tools_->set_scans({fake_scan({}, 0, 2)});
    EXPECT_TRUE(guard_test::iterate_until([&] { return lock->report().done; }, 5000));
    EXPECT_EQ(calls_on(container_.loop),
              (Strings{"Encrypted.Lock", "Encrypted.Lock", "Encrypted.Lock", "Loop.Delete"}));
}

// After a forced unmount the drive is unmounted and still unlocked: a Lock that fails, whatever
// the reason, never ends the lock; it is tried once more, then the lock waits (Pending, with
// udisks' words) before it tries again.
TEST_F(SecureLockTest, ALockThatFailsAfterAForcedUnmountWaitsAndTriesAgain) {
    tools_->set_scans({fake_scan({}, 0, 1)}); // a program it cannot see, which ends later
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    fake_->fail_next("Encrypted.Lock", kFailed, "Error locking /dev/dm-0: something else");
    fake_->fail_next("Encrypted.Lock", kFailed, "Error locking /dev/dm-0: something else");
    const auto lock = lock_of(request());
    std::size_t locks_when_pending = 0;
    const auto waiting = run(*lock, [&](const SecureLockReport& report) {
        locks_when_pending = calls_on(container_.loop).size();
        return is_pending(report);
    });
    ASSERT_FALSE(waiting.empty());
    for (const SecureLockReport& report : waiting) {
        EXPECT_NE(report.stage, SecureLockStage::Failed);
    }
    ASSERT_EQ(waiting.back().stage, SecureLockStage::Pending);
    EXPECT_EQ(locks_when_pending, 2u); // the Lock and its one quick retry, then the wait
    EXPECT_NE(waiting.back().message.find("something else"), std::string::npos)
        << waiting.back().message;
    tools_->set_scans({fake_scan({}, 0, 0)});
    EXPECT_TRUE(guard_test::iterate_until([&] { return lock->report().done; }, 5000));
    EXPECT_TRUE(lock->report().locked);
    EXPECT_EQ(calls_on(container_.loop),
              (Strings{"Encrypted.Lock", "Encrypted.Lock", "Encrypted.Lock", "Loop.Delete"}));
}

// An image inside the drive that goes by itself (Autoclear, as disk image mounters set it) goes at
// its Lock after the drive was unmounted by force: its Delete is refused, yet it no longer holds
// the drive, which locks.
TEST_F(SecureLockTest, AnInnerLoopThatWentByItselfNoLongerHoldsTheLock) {
    const std::string inner = fake_->add_loop(fake_udisks::bytes_of(mount_ + "/image.madder"));
    ASSERT_TRUE(client_->unlock(inner, fake_udisks::kPassphrase).is_ok());
    ASSERT_TRUE(client_->set_autoclear(inner, true).is_ok());
    mark_calls();
    fake_->fail_next("Encrypted.Lock", kFailed, kBusyLock);          // the inner Lock at first
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy"); // the drive's
    const auto lock = lock_of(request());
    EXPECT_TRUE(run(*lock).back().locked);
    EXPECT_EQ(client_->backing_file(inner).value(), "");
    EXPECT_EQ(calls_on(container_.loop), (Strings{"Encrypted.Lock", "Loop.Delete"}));
}

// A drive unmounted by force before (a lock pending when the guard restarted) shows no mount
// point, yet it is still unlocked and held: its holders are found by its device's number.
TEST_F(SecureLockTest, ADriveWithNoMountPointIsScannedByItsDeviceNumber) {
    ASSERT_TRUE(client_->unmount(container_.cleartext).is_ok());
    const dev_t device = client_->device_number(container_.cleartext).value();
    tools_->set_scans({fake_scan({fake_user(4000005, "bash")}), fake_scan({})});
    fake_->fail_next("Encrypted.Lock", kFailed, kBusyLock); // bash held it until it ended
    const auto lock = lock_of(request());
    EXPECT_TRUE(run(*lock).back().locked);
    ASSERT_FALSE(tools_->scanned().empty());
    EXPECT_EQ(tools_->scanned().front(), std::vector<dev_t>{device});
    ASSERT_FALSE(tools_->ended().empty());
    EXPECT_EQ(tools_->ended().front(), std::vector<pid_t>{4000005});
}

TEST_F(SecureLockTest, WritesTheCrashNoteBeforeTheUnmount) {
    auto crashed = request(LockReason::Crash);
    madder::CrashNote note;
    note.version = "0.9.0";
    note.started_us = 1766200000LL * G_USEC_PER_SEC;
    note.ended_us = 1766203723LL * G_USEC_PER_SEC;
    note.record.signal = SIGSEGV;
    note.record.frame_count = 1;
    note.record.frames[0] = 0x1234;
    crashed.crash = note;
    struct stat folder_status {};
    ASSERT_EQ(::stat(mount_.c_str(), &folder_status), 0);
    fake_->set_property(container_.cleartext, "Block", "DeviceNumber",
                        g_variant_new_uint64(folder_status.st_dev)); // the drive's own folder
    const std::string folder = mount_ + "/.madder/crash/";
    const std::string name = madder::crash_note_name(note.ended_us);
    std::atomic<bool> there{false};
    fake_->before_next("Filesystem.Unmount",
                       [&] { there = exists("mount/.madder/crash/" + name); });
    const auto lock = lock_of(crashed);
    const auto reports = run(*lock);
    EXPECT_TRUE(there);
    EXPECT_EQ(reports.back().note_error, "");
    EXPECT_EQ(bytes_of("mount/.madder/crash/" + name), madder::crash_note_text(note));
}

// A file system over the drive's folder (here the drive is given a number that the folder's disk
// does not have): the note is refused rather than written outside the container (R1f-7).
TEST_F(SecureLockTest, WritesNoCrashNoteIntoWhatIsMountedOverTheDrive) {
    auto crashed = request(LockReason::Crash);
    crashed.crash = madder::CrashNote{};
    struct stat folder_status {};
    ASSERT_EQ(::stat(mount_.c_str(), &folder_status), 0);
    fake_->set_property(container_.cleartext, "Block", "DeviceNumber",
                        g_variant_new_uint64(folder_status.st_dev + 1)); // another device
    const auto lock = lock_of(crashed);
    const auto reports = run(*lock);
    EXPECT_NE(reports.back().note_error.find(madder::kCrashNoteNotOnDriveReason), std::string::npos)
        << reports.back().note_error;
    EXPECT_FALSE(exists("mount/.madder/crash"));
    EXPECT_TRUE(reports.back().locked);
}

// Mounted again while the lock pends after a forced unmount: each look unmounts it again (R1f-7).
TEST_F(SecureLockTest, UnmountsAgainADriveMountedAgainWhileTheLockPends) {
    tools_->set_scans({fake_scan({}, 0, 1)}); // a program it cannot see
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    fake_->fail_next("Encrypted.Lock", kFailed, kBusyLock);
    fake_->fail_next("Encrypted.Lock", kFailed, kBusyLock);
    const auto lock = lock_of(request());
    ASSERT_FALSE(run(*lock, is_pending).empty());
    ASSERT_TRUE(client_->mount(container_.cleartext).is_ok()); // one click in the sidebar
    EXPECT_TRUE(guard_test::iterate_until(
        [&] {
            const auto points = client_->mount_points(container_.cleartext);
            return points && points.value().empty();
        },
        5000));
    const Strings calls = calls_on(container_.cleartext);
    EXPECT_EQ(std::count(calls.begin(), calls.end(), "Filesystem.Unmount force"), 2)
        << calls.size();
    tools_->set_scans({fake_scan({}, 0, 0)});
    EXPECT_TRUE(guard_test::iterate_until([&] { return lock->report().done; }, 5000));
}

// /proc cannot be listed (EMFILE, ENOMEM): the scan fails, which is no reason never to try the
// Lock: it is tried as for holders it cannot see, every unseen_retry_ms (R1f-8).
TEST_F(SecureLockTest, TriesTheLockWhileTheScanOfProgramsFails) {
    tools_->set_scan_fails(true);
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    madder::SecureLockTimes times = guard_test::kShortTimes;
    times.unseen_retry_ms = 100;
    madder::SecureLock lock(request(), services(), tools_->tools(), times);
    run(lock, [](const SecureLockReport& report) { return report.locked; });
    EXPECT_TRUE(lock.report().locked);
    const Strings calls = calls_on(container_.loop);
    EXPECT_NE(std::find(calls.begin(), calls.end(), "Encrypted.Lock"), calls.end());
}

// logind waits about 5 s at sleep and shutdown: one round of endings, and the end of the IDE that
// did not answer only after the forced unmount (R1f-10, S3b-4).
TEST_F(SecureLockTest, AtSleepEndsInOneRoundThenUnmountsByForce) {
    const madder::DriveUsers stubborn = fake_scan({fake_user(4000002, "stubborn")});
    tools_->set_scans({stubborn, stubborn, stubborn, stubborn, stubborn, stubborn, stubborn});
    fake_->fail_next("Filesystem.Unmount", kBusy, "target is busy");
    StandIn ide;
    auto sleeping = request(LockReason::Sleep);
    sleeping.ide = ide_process(4000009, ide.fd, false);
    const auto lock = lock_of(sleeping);
    run(*lock, is_pending);
    EXPECT_EQ(tools_->ended().size(), 2u); // one round at the start, one at the first look
    const Strings calls = calls_on(container_.cleartext);
    EXPECT_NE(std::find(calls.begin(), calls.end(), "Filesystem.Unmount force"), calls.end());
    EXPECT_EQ(tools_->ide_endings(), std::vector<int>{madder::kSleepEndGraceMs}); // S3b-4
}

// udisks lists every mount of the drive, sorted by path: a bind mount of a subfolder may come
// first. The note goes to the mount udisks made, the registered one (R1f-11).
TEST_F(SecureLockTest, WritesTheCrashNoteAtTheRegisteredMountAmongSeveral) {
    struct stat folder_status {};
    ASSERT_EQ(::stat(mount_.c_str(), &folder_status), 0);
    fake_->set_property(container_.cleartext, "Block", "DeviceNumber",
                        g_variant_new_uint64(folder_status.st_dev));
    make_folder("a-bind-of-a-subfolder");
    const std::string first = at("a-bind-of-a-subfolder");
    const char* listed[] = {first.c_str(), mount_.c_str(), nullptr};
    fake_->set_property(container_.cleartext, "Filesystem", "MountPoints",
                        g_variant_new_bytestring_array(listed, -1));
    auto crashed = request(LockReason::Crash);
    crashed.crash = madder::CrashNote{};
    const auto lock = lock_of(crashed);
    const auto reports = run(*lock, is_pending);
    EXPECT_EQ(reports.front().note_error, "");
    EXPECT_TRUE(exists("mount/.madder/crash"));
}

TEST_F(SecureLockTest, LocksNothingWhenNoLoopHoldsTheFileAnyMore) {
    auto moved = request();
    moved.container.inode += 1; // the loop holds another container now: another file, and
    moved.container.fs_uuid = "11111111-2222-4333-8444-555555555555"; // another file system
    const auto lock = lock_of(moved);
    const auto reports = run(*lock);
    EXPECT_TRUE(reports.back().locked);
    EXPECT_EQ(calls_on(container_.cleartext), Strings{});
    EXPECT_EQ(calls_on(container_.loop), Strings{});
}

// A refusal before the Lock is looked into again (R1f-5): the drive unmounted or locked meanwhile,
// or a passing udisks error, is not the end of the lock.
TEST_F(SecureLockTest, LooksAgainAfterARefusalAndLocksWhatIsStillThere) {
    fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotMounted",
                     "Device `/dev/dm-0' is not mounted");
    const auto lock = lock_of(request());
    const auto reports = run(*lock);
    const std::vector<SecureLockStage> stages = stages_of(reports);
    EXPECT_NE(std::find(stages.begin(), stages.end(), SecureLockStage::Locked), stages.end());
    EXPECT_EQ(std::find(stages.begin(), stages.end(), SecureLockStage::Failed), stages.end());
    EXPECT_TRUE(reports.back().locked);
}

TEST_F(SecureLockTest, ALockRefusedAsNotUnlockedIsLookedIntoAgain) {
    fake_->fail_next("Encrypted.Lock", kFailed, "Device /dev/loop0 is not unlocked");
    const auto lock = lock_of(request());
    const auto reports = run(*lock);
    const std::vector<SecureLockStage> stages = stages_of(reports);
    EXPECT_NE(std::find(stages.begin(), stages.end(), SecureLockStage::Locked), stages.end());
    EXPECT_EQ(std::find(stages.begin(), stages.end(), SecureLockStage::Failed), stages.end());
    EXPECT_TRUE(reports.back().locked);
}

TEST_F(SecureLockTest, FailsWhenUdisksRefusesTheUnmount) {
    for (int i = 0; i < madder::kLockStarts; ++i) {
        fake_->fail_next("Filesystem.Unmount", "org.freedesktop.UDisks2.Error.NotAuthorized", "no");
    }
    const auto lock = lock_of(request());
    const auto reports = run(*lock);
    ASSERT_EQ(reports.size(), 1u);
    EXPECT_EQ(reports[0].stage, SecureLockStage::Failed);
    EXPECT_TRUE(reports[0].done);
    EXPECT_FALSE(reports[0].locked);
    EXPECT_EQ(reports[0].message, std::string("Could not lock the encrypted project: ") +
                                      madder::kUdisksNotAuthorizedReason);
    EXPECT_EQ(calls_on(container_.loop), Strings{});
}

TEST_F(SecureLockTest, CanBeDestroyedWhileAStepRuns) {
    auto lock = lock_of(request());
    int told = 0;
    lock->start([&](const SecureLockReport&) { ++told; });
    lock.reset();
    guard_test::iterate_for(500);
    EXPECT_EQ(told, 0);
}

TEST(SecureLockTimesTest, TheDefaultsAreTheRealTimes) {
    const madder::SecureLockTimes times;
    EXPECT_EQ(times.lock_retry_ms, 1000);
    EXPECT_EQ(times.watch_ms, 1000);
    EXPECT_EQ(times.unseen_retry_ms, 30000);
    EXPECT_EQ(times.second_clean_ms, 10000);
    EXPECT_EQ(times.gvfs_stop_wait_ms, 3000);
    EXPECT_EQ(times.rounds, 3);
    EXPECT_EQ(times.step_watch_ms, 20000);
}

} // namespace
