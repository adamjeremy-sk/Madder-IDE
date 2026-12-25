// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A container opened on the fake udisks for the tests of the guard's lock, in a temporary home,
// with fake finders and enders that never reach a real process.

#pragma once

#include <sys/sysmacros.h>
#include <sys/types.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "apps/vermilion-guard/secure_lock.h"
#include "fake_udisks.h"
#include "trace_fixture.h"

namespace guard_test {

// The file system UUID the fixture's container is formatted with.
inline const std::string kFsUuid = "0f3a7c1e-5b2d-4c8e-9a1f-3d6b8e2c4a70";

// Short times for the tests (the real ones are checked apart): Lock again after 50 ms, a look
// every 50 ms, unseen holders retried only when one ends, the second cleaning after 50 ms, gvfs's
// daemon waited for 300 ms, 3 rounds.
inline constexpr vermilion::SecureLockTimes kShortTimes{50, 50, 600000, 50, 300, 3};

// A program as the fake finder gives it: a pid no real process is asked about, holding a file on
// `device` (the drive's, 252:0, unless told): a scan that is not asked about that device does not
// find it.
vermilion::DriveUser fake_user(pid_t pid, const std::string& comm, dev_t device = makedev(252, 0));

// The scans that find `users`, `others` and `hidden`.
vermilion::DriveUsers fake_scan(std::vector<vermilion::DriveUser> users, int others = 0,
                                int hidden = 0);

// The fake parts of a lock: the scans the test gives, the endings and unmounts written down; the
// login check's find and the cleanings are the real ones, unless the test holds them. Its tools
// hold it through a shared pointer, so a worker that outlives the test still finds it; a mutex
// guards it, since the lock's workers call it.
class FakeLockTools : public std::enable_shared_from_this<FakeLockTools> {
public:
    // What the scans give, in turn; the last of them again and again (none: nothing).
    void set_scans(std::vector<vermilion::DriveUsers> scans);
    // Every scan fails, as when /proc cannot be listed.
    void set_scan_fails(bool fails);
    void set_table(std::vector<vermilion::MountEntry> table);
    // Whether fusermount works without -z.
    void set_fuse_polite(bool polite);
    // The next `count` finds of the login check wait, as on a udisks or a file that does not
    // answer, until release(); then they fail.
    void hold_finds(int count);
    // The next `count` checks of a ContainerOpened wait, as on a disk that does not answer, until
    // release(); then they refuse.
    void hold_checks(int count);
    // From now on every cleaning waits, as on a thumbnail of a mount that does not answer, until
    // release(); then it cleans nothing.
    void hold_cleanings();
    // From now on each ending takes its whole grace (its programs never end by themselves), and
    // `started` is called (on the worker) as each begins.
    void set_slow_endings(std::function<void()> started);
    int endings_started() const;
    // From now on every cleaning cleans nothing and gives `message`, as one whose recently used
    // files list could not be written back.
    void set_clean_message(const std::string& message);
    // Lets every held find, check and cleaning go (the fixture does it at the end of each test).
    void release();
    int finds() const;     // finds started so far
    int cleanings() const; // cleanings started so far

    std::vector<std::vector<dev_t>> scanned() const; // the devices of each scan
    std::vector<std::vector<pid_t>> ended() const;   // the pids of each ending
    std::vector<int> graces() const;                 // the grace of each ending
    std::vector<int> ide_endings() const;            // the grace of each ending of the IDE
    std::vector<std::string> fuse_calls() const;     // "PLACE" or "PLACE lazy"

    vermilion::LockTools tools();

private:
    mutable std::mutex mutex_;
    std::vector<vermilion::DriveUsers> scans_;
    std::size_t next_scan_ = 0;
    bool scan_fails_ = false;
    std::vector<vermilion::MountEntry> table_;
    bool fuse_polite_ = true;
    int finds_to_hold_ = 0;
    int checks_to_hold_ = 0;
    bool hold_cleanings_ = false;
    std::optional<std::string> clean_message_;
    bool released_ = false;
    int finds_ = 0;
    int cleanings_ = 0;
    bool slow_endings_ = false;
    std::function<void()> ending_started_;
    int endings_started_ = 0;
    std::condition_variable release_;
    std::vector<std::vector<dev_t>> scanned_;
    std::vector<std::vector<pid_t>> ended_;
    std::vector<int> graces_;
    std::vector<int> ide_endings_;
    std::vector<std::string> fuse_calls_;
};

// Each test gets a temporary home (TraceTest), a fake udisks, and the container
// root_/0f3a7c1e.madder attached, unlocked, formatted with kFsUuid and mounted at mount_
// (root_/mount, a folder with .vermilion in it standing in for the mount).
class LockTest : public TraceTest {
protected:
    void SetUp() override;
    void TearDown() override;

    // The person's folders in the test's home: cache, data, state and run.
    vermilion::TraceFolders folders() const;
    // A lock of the container for `reason`, by this person, with no IDE.
    vermilion::LockRequest
    request(vermilion::LockReason reason = vermilion::LockReason::Idle) const;
    // An IDE's process with the pid `pid`, `pidfd` standing in for its own, that answered LockNow
    // or did not.
    static std::shared_ptr<vermilion::IdeProcess> ide_process(pid_t pid, int pidfd, bool answered);
    // udisks (another client on the fake's bus) and no user manager.
    vermilion::SecureLockServices services() const;
    // A lock of `request` with the fake tools and kShortTimes.
    std::unique_ptr<vermilion::SecureLock> lock_of(const vermilion::LockRequest& request) const;
    // Starts `lock` and runs the main loop until a report is done, or `until` (kept by the lock)
    // holds for one, at most 10 s: every report so far. Later reports go on into reports_.
    std::vector<vermilion::SecureLockReport>
    run(vermilion::SecureLock& lock,
        const std::function<bool(const vermilion::SecureLockReport&)>& until = nullptr);
    // The container attached, unlocked, formatted and mounted once more after a lock, as an IDE
    // that opens it again does: its facts now (udisks gives it another loop and cleartext device).
    vermilion::GuardContainer unlocked_again();
    // From now on calls_on() counts only the calls udisks gets after this.
    void mark_calls();
    // The calls udisks got for `object` since the last mark (the end of SetUp() at first), in
    // order: "Filesystem.Unmount", with " force" when forced.
    std::vector<std::string> calls_on(const std::string& object) const;
    // The URI of `name` on the drive.
    std::string uri_of(const std::string& name) const;
    // udisks stops answering (its thread held inside a call a thread of the test makes) until
    // release_udisks(), which TearDown() also does.
    void hold_udisks();
    void release_udisks();

    std::unique_ptr<fake_udisks::FakeUdisks> fake_;
    std::optional<vermilion::UdisksClient> client_;
    std::shared_ptr<FakeLockTools> tools_ = std::make_shared<FakeLockTools>();
    vermilion::GuardContainer container_;
    std::string mount_;
    int fd_ = -1;
    std::size_t calls_mark_ = 0;
    std::vector<vermilion::SecureLockReport> reports_; // every report of the lock run() started
    bool stop_ = false;
    std::thread udisks_holder_;
    std::shared_ptr<std::atomic<bool>> udisks_go_;
};

} // namespace guard_test
