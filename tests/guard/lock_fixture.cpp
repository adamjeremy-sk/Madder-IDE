// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lock tests' container on the fake udisks, and the fake finder, enders and mount table.

#include "lock_fixture.h"

#include <sys/sysmacros.h>

#include <algorithm>

#include <mutex>

#include <map>

#include <fcntl.h>
#include <glib.h>
#include <sys/stat.h>
#include <unistd.h>

#include "apps/vermilion-guard/container_check.h"
#include "apps/vermilion-guard/login_sweep.h"
#include "apps/vermilion-guard/trace_prefixes.h"
#include "test_loop.h"

namespace guard_test {

using vermilion::DriveUsers;
using vermilion::LockTools;

namespace {

// The device each fake user holds, by pid (R1f-14: the fake finder honours the devices it is
// asked about).
std::mutex g_devices_mutex;
std::map<pid_t, dev_t>& user_devices() {
    static std::map<pid_t, dev_t> devices;
    return devices;
}

} // namespace

vermilion::DriveUser fake_user(pid_t pid, const std::string& comm, dev_t device) {
    const std::lock_guard<std::mutex> held(g_devices_mutex);
    user_devices()[pid] = device;
    return {pid, comm, 1, vermilion::kHoldFile};
}

DriveUsers fake_scan(std::vector<vermilion::DriveUser> users, int others, int hidden) {
    return {std::move(users), others, hidden};
}

void FakeLockTools::set_scans(std::vector<DriveUsers> scans) {
    const std::lock_guard<std::mutex> held(mutex_);
    scans_ = std::move(scans);
    next_scan_ = 0;
}

void FakeLockTools::set_scan_fails(bool fails) {
    const std::lock_guard<std::mutex> held(mutex_);
    scan_fails_ = fails;
}

void FakeLockTools::set_table(std::vector<vermilion::MountEntry> table) {
    const std::lock_guard<std::mutex> held(mutex_);
    table_ = std::move(table);
}

void FakeLockTools::set_fuse_polite(bool polite) {
    const std::lock_guard<std::mutex> held(mutex_);
    fuse_polite_ = polite;
}

void FakeLockTools::hold_finds(int count) {
    const std::lock_guard<std::mutex> held(mutex_);
    finds_to_hold_ = count;
}

void FakeLockTools::hold_checks(int count) {
    const std::lock_guard<std::mutex> held(mutex_);
    checks_to_hold_ = count;
}

void FakeLockTools::hold_cleanings() {
    const std::lock_guard<std::mutex> held(mutex_);
    hold_cleanings_ = true;
}

void FakeLockTools::set_slow_endings(std::function<void()> started) {
    const std::lock_guard<std::mutex> held(mutex_);
    slow_endings_ = true;
    ending_started_ = std::move(started);
}

int FakeLockTools::endings_started() const {
    const std::lock_guard<std::mutex> held(mutex_);
    return endings_started_;
}

void FakeLockTools::set_clean_message(const std::string& message) {
    const std::lock_guard<std::mutex> held(mutex_);
    clean_message_ = message;
}

void FakeLockTools::release() {
    {
        const std::lock_guard<std::mutex> held(mutex_);
        released_ = true;
    }
    release_.notify_all();
}

int FakeLockTools::finds() const {
    const std::lock_guard<std::mutex> held(mutex_);
    return finds_;
}

int FakeLockTools::cleanings() const {
    const std::lock_guard<std::mutex> held(mutex_);
    return cleanings_;
}

std::vector<std::vector<dev_t>> FakeLockTools::scanned() const {
    const std::lock_guard<std::mutex> held(mutex_);
    return scanned_;
}

std::vector<std::vector<pid_t>> FakeLockTools::ended() const {
    const std::lock_guard<std::mutex> held(mutex_);
    return ended_;
}

std::vector<int> FakeLockTools::graces() const {
    const std::lock_guard<std::mutex> held(mutex_);
    return graces_;
}

std::vector<int> FakeLockTools::ide_endings() const {
    const std::lock_guard<std::mutex> held(mutex_);
    return ide_endings_;
}

std::vector<std::string> FakeLockTools::fuse_calls() const {
    const std::lock_guard<std::mutex> held(mutex_);
    return fuse_calls_;
}

LockTools FakeLockTools::tools() {
    const std::shared_ptr<FakeLockTools> self = shared_from_this();
    LockTools tools;
    tools.find_users = [self](const std::vector<dev_t>& devices, bool) {
        const std::lock_guard<std::mutex> held(self->mutex_);
        self->scanned_.push_back(devices);
        if (self->scan_fails_) {
            return vermilion::Result<DriveUsers>::err({"Could not look at the running programs"});
        }
        DriveUsers found;
        if (!self->scans_.empty()) {
            found = self->scans_[std::min(self->next_scan_, self->scans_.size() - 1)];
            ++self->next_scan_;
        }
        const std::lock_guard<std::mutex> devices_held(g_devices_mutex);
        found.users.erase(std::remove_if(found.users.begin(), found.users.end(),
                                         [&devices](const vermilion::DriveUser& user) {
                                             const auto held = user_devices().find(user.pid);
                                             return held != user_devices().end() &&
                                                    std::find(devices.begin(), devices.end(),
                                                              held->second) == devices.end();
                                         }),
                          found.users.end()); // only the users of a device it was asked about
        return vermilion::Result<DriveUsers>::ok(found);
    };
    tools.end_users = [self](const std::vector<vermilion::DriveUser>& to_end, int grace_ms) {
        std::function<void()> started;
        bool slow = false;
        {
            const std::lock_guard<std::mutex> held(self->mutex_);
            ++self->endings_started_;
            started = self->ending_started_;
            slow = self->slow_endings_;
        }
        if (started) {
            started();
        }
        if (slow) {
            g_usleep(static_cast<gulong>(grace_ms) * 1000);
        }
        const std::lock_guard<std::mutex> held(self->mutex_);
        vermilion::EndReport report;
        std::vector<pid_t> pids;
        for (const vermilion::DriveUser& user : to_end) {
            pids.push_back(user.pid);
            report.ended.push_back({user.pid, user.comm});
        }
        self->ended_.push_back(pids);
        self->graces_.push_back(grace_ms);
        return report;
    };
    tools.end_ide = [self](int /*pidfd*/, int grace_ms) {
        const std::lock_guard<std::mutex> held(self->mutex_);
        self->ide_endings_.push_back(grace_ms);
        return true;
    };
    tools.read_mounts = [self] {
        const std::lock_guard<std::mutex> held(self->mutex_);
        return vermilion::Result<std::vector<vermilion::MountEntry>>::ok(self->table_);
    };
    tools.fuse_unmount = [self](const std::string& point, bool lazy) {
        const std::lock_guard<std::mutex> held(self->mutex_);
        self->fuse_calls_.push_back(point + (lazy ? " lazy" : ""));
        return lazy || self->fuse_polite_;
    };
    tools.find_unlocked = [self](const vermilion::UdisksClient& udisks, uid_t uid) {
        {
            std::unique_lock<std::mutex> held(self->mutex_);
            ++self->finds_;
            if (self->finds_to_hold_ > 0) {
                --self->finds_to_hold_;
                self->release_.wait(held, [&self] { return self->released_; });
                return vermilion::UdisksResult<std::vector<vermilion::GuardContainer>>(
                    vermilion::UdisksError{vermilion::UdisksFailure::NoUdisks, "held"});
            }
        }
        return vermilion::find_unlocked_containers(udisks, uid);
    };
    tools.check_container = [self](const vermilion::GuardContainer& container,
                                   const vermilion::UdisksClient& udisks, uid_t uid) {
        {
            std::unique_lock<std::mutex> held(self->mutex_);
            if (self->checks_to_hold_ > 0) {
                --self->checks_to_hold_;
                self->release_.wait(held, [&self] { return self->released_; });
                return vermilion::Status::err({"held"});
            }
        }
        return vermilion::check_container_with_udisks(container, udisks, uid);
    };
    // The fake's device numbers are never given twice, as the kernel's numbers of its disks.
    tools.opening_number = [](const vermilion::UdisksClient& udisks, const std::string& cleartext) {
        const vermilion::UdisksResult<dev_t> device = udisks.device_number(cleartext);
        return device ? static_cast<std::uint64_t>(device.value()) + 1 : 0;
    };
    tools.clean = [self](const vermilion::TraceWork& work, const vermilion::SystemdUser* systemd,
                         int stop_wait_ms) {
        {
            std::unique_lock<std::mutex> held(self->mutex_);
            ++self->cleanings_;
            if (self->hold_cleanings_ && !self->released_) {
                self->release_.wait(held, [&self] { return self->released_; });
                return vermilion::TraceReport{}; // the test's folders may be gone by now
            }
            if (self->clean_message_) {
                return vermilion::TraceReport{0, *self->clean_message_};
            }
        }
        return vermilion::clean_traces(work, systemd, stop_wait_ms);
    };
    return tools;
}

void LockTest::SetUp() {
    TraceTest::SetUp();
    fake_ = std::make_unique<fake_udisks::FakeUdisks>();
    GDBusConnection* bus = fake_->connect();
    ASSERT_NE(bus, nullptr);
    client_.emplace(bus);
    g_object_unref(bus);
    mount_ = at("mount");
    make_folder("mount/.vermilion");
    make_file("0f3a7c1e.madder", "a container");
    fd_ = ::open(at("0f3a7c1e.madder").c_str(), O_RDWR | O_CLOEXEC);
    ASSERT_GE(fd_, 0);
    fake_udisks::Script script;
    script.mount_point = mount_;
    fake_->set_script(script);
    const auto loop = client_->loop_setup(fd_);
    ASSERT_TRUE(loop.is_ok());
    const auto clear = client_->unlock(loop.value(), fake_udisks::kPassphrase);
    ASSERT_TRUE(clear.is_ok());
    ASSERT_TRUE(client_->set_autoclear(loop.value(), true).is_ok());
    ASSERT_TRUE(client_->format_ext4(clear.value(), "0f3a7c1e", kFsUuid).is_ok());
    ASSERT_TRUE(client_->mount(clear.value()).is_ok());
    struct stat info {};
    ASSERT_EQ(::fstat(fd_, &info), 0);
    container_ = {at("0f3a7c1e.madder"),
                  static_cast<std::uint64_t>(info.st_dev),
                  static_cast<std::uint64_t>(info.st_ino),
                  loop.value(),
                  clear.value(),
                  clear.value(),
                  mount_,
                  "0f3a7c1e",
                  kFsUuid};
    mark_calls();
}

void LockTest::TearDown() {
    release_udisks();
    tools_->release(); // no worker stays held after the test
    if (fd_ >= 0) {
        ::close(fd_);
    }
    client_.reset();
    fake_.reset();
    TraceTest::TearDown();
}

vermilion::TraceFolders LockTest::folders() const {
    return {at("cache"), at("data"), at("state"), at("run"), at("home")};
}

vermilion::LockRequest LockTest::request(vermilion::LockReason reason) const {
    vermilion::LockRequest request;
    request.container = container_;
    request.reason = reason;
    request.uid = ::getuid();
    request.folders = folders();
    return request;
}

std::shared_ptr<vermilion::IdeProcess> LockTest::ide_process(pid_t pid, int pidfd, bool answered) {
    const auto process = std::make_shared<vermilion::IdeProcess>(pid, pidfd, 500);
    answered ? process->spoke() : process->silent();
    return process;
}

vermilion::SecureLockServices LockTest::services() const {
    return {client_->with_timeout(client_->timeout_ms()), nullptr};
}

std::unique_ptr<vermilion::SecureLock>
LockTest::lock_of(const vermilion::LockRequest& request) const {
    return std::make_unique<vermilion::SecureLock>(request, services(), tools_->tools(),
                                                   kShortTimes);
}

std::vector<vermilion::SecureLockReport>
LockTest::run(vermilion::SecureLock& lock,
              const std::function<bool(const vermilion::SecureLockReport&)>& until) {
    reports_.clear();
    stop_ = false;
    // The lock may tell more after this returns (a lock that waits): only members are touched.
    lock.start([this, until](const vermilion::SecureLockReport& report) {
        reports_.push_back(report);
        stop_ = stop_ || report.done || (until && until(report));
    });
    EXPECT_TRUE(iterate_until([this] { return stop_; }, 10000)) << "the lock did not end";
    return reports_;
}

vermilion::GuardContainer LockTest::unlocked_again() {
    vermilion::GuardContainer again = container_;
    const auto loop = client_->loop_setup(fd_);
    EXPECT_TRUE(loop.is_ok());
    const auto clear = client_->unlock(loop.value(), fake_udisks::kPassphrase);
    EXPECT_TRUE(clear.is_ok());
    EXPECT_TRUE(client_->set_autoclear(loop.value(), true).is_ok());
    EXPECT_TRUE(client_->format_ext4(clear.value(), again.digits, again.fs_uuid).is_ok());
    EXPECT_TRUE(client_->mount(clear.value()).is_ok());
    again.loop = loop.value();
    again.cleartext = again.filesystem = clear.value();
    return again;
}

void LockTest::mark_calls() {
    calls_mark_ = fake_->calls().size();
}

std::vector<std::string> LockTest::calls_on(const std::string& object) const {
    std::vector<std::string> calls;
    const std::vector<fake_udisks::Call> all = fake_->calls();
    for (std::size_t i = calls_mark_; i < all.size(); ++i) {
        const fake_udisks::Call& call = all[i];
        if (call.object == object) {
            const bool forced = call.arguments.find("'force'") != std::string::npos;
            calls.push_back(call.method + (forced ? " force" : ""));
        }
    }
    return calls;
}

std::string LockTest::uri_of(const std::string& name) const {
    return vermilion::drive_uri_prefix(mount_) + name;
}

void LockTest::hold_udisks() {
    const auto go = udisks_go_ = std::make_shared<std::atomic<bool>>(false);
    const auto entered = std::make_shared<std::atomic<bool>>(false);
    fake_->before_next("Loop.SetAutoclear", [go, entered] {
        *entered = true;
        while (!*go) {
            g_usleep(1000);
        }
    });
    udisks_holder_ = std::thread([this] { client_->set_autoclear(container_.loop, true); });
    while (!*entered) {
        g_usleep(1000);
    }
}

void LockTest::release_udisks() {
    if (udisks_holder_.joinable()) {
        *udisks_go_ = true;
        udisks_holder_.join();
    }
}

} // namespace guard_test
