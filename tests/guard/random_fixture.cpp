// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// A random run's frame: its beginning and end, what the test does by hand, and what must hold while
// it lasts, by the guard's log, its fakes and what the test did.

#include "random_fixture.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cstdio>

namespace guard_test {

namespace {

const std::string kSecondDigits = "1a2b3c4d";
const std::string kSecondUuid = "1a2b3c4d-5b2d-4c8e-9a1f-3d6b8e2c4a70";

// The process of a pidfd of this process.
pid_t pid_of(int pidfd) {
    g_autofree char* text = nullptr;
    const std::string info = "/proc/self/fdinfo/" + std::to_string(pidfd);
    g_file_get_contents(info.c_str(), &text, nullptr, nullptr);
    const char* line = text != nullptr ? g_strstr_len(text, -1, "\nPid:") : nullptr;
    return line != nullptr ? static_cast<pid_t>(g_ascii_strtoll(line + 5, nullptr, 10)) : 0;
}

} // namespace

void RandomTest::SetUp() {
    ServiceTest::SetUp();
    fake_udisks::Script script;
    script.mount_point = mount_;
    script.reuse_numbers = true;
    fake_->set_script(script);
    projects_[0].container = container_;
    projects_[0].fd = fd_;
    projects_[0].number = fake_->device_number(container_.cleartext);
    make_file(kSecondDigits + ".madder", "another");
    projects_[1].fd = ::open(at(kSecondDigits + ".madder").c_str(), O_RDWR | O_CLOEXEC);
    struct stat info {};
    ASSERT_EQ(::fstat(projects_[1].fd, &info), 0);
    vermilion::GuardContainer& second = projects_[1].container;
    second = container_;
    second.file = at(kSecondDigits + ".madder");
    second.device = info.st_dev;
    second.inode = info.st_ino;
    second.digits = kSecondDigits;
    second.fs_uuid = kSecondUuid;
    lock_by_hand(projects_[0]);
    second.loop = second.cleartext = second.filesystem = "/none";
}

void RandomTest::TearDown() {
    child_.reset();
    if (projects_[1].fd >= 0) {
        ::close(projects_[1].fd);
    }
    ServiceTest::TearDown();
}

void RandomTest::violation(const std::string& what) {
    if (wrong_.empty()) {
        wrong_ = what;
        trace_ += "  !! " + what + "\n";
    }
}

void RandomTest::hear(const std::string& line) {
    trace_ += "    " + line + "\n";
    const auto says = [&line](const char* words) { return line.find(words) != std::string::npos; };
    if (says("Registered ")) {
        const std::string id = line.substr(line.find("ide-"), line.find(" for ") - 11);
        if (line.find("IDE " + std::to_string(::getpid())) != std::string::npos) {
            mine_id_ = id;
        }
        return;
    }
    const std::string id = line.substr(std::min(line.find("ide-"), line.size()));
    const Who who = !mine_id_.empty() && id.rfind(mine_id_ + " ", 0) == 0 ? Who::Mine : Who::Child;
    if (says("Asked ")) {
        const bool sleep = says("(sleep)");
        const bool logout = says("(logout)");
        bool runs = false;
        asked_ide_ = who;
        for (Project& each : projects_) {
            runs = runs || each.locking;
            if (each.who == who) {
                each.asked = true;
            }
        }
        if ((sleep && !slept_) || (logout && !logged_out_)) {
            violation("asked for a lock for a reason that is none");
        }
        if (!sleep && !logout && !idles_ && !runs) {
            violation("asked for an idle lock with no idle time");
        }
        return;
    }
    for (Project& each : projects_) {
        if (!says(each.container.digits.c_str())) {
            continue;
        }
        if (says("Locking the container")) {
            each.locking = true;
            each.failed = false;
            asked_ide_ = Who::Nobody;
            endings_when_given_up_ = -1;
        } else if (says("lock is given up")) {
            each.locking = each.asked = false;
            const bool others = projects_[0].locking || projects_[1].locking;
            endings_when_given_up_ = others ? -1 : shared_->endings.load();
        } else if (says("is not locked: Could not lock")) {
            each.failed = true;
        } else if (says(" is locked")) {
            each.locking = false;
        } else if (says(" opened the container")) {
            if (each.taken && each.who != who) {
                violation("two IDEs have one project");
            }
            if (each.who == who) {
                each.asked = each.asked || asked_ide_ == who;
                each.taken = true; // a lock that ran already and goes on was asked for before this
            }
        }
    }
}

void RandomTest::look() {
    for (Project& each : projects_) {
        if (each.taken && !is_unlocked(each)) {
            if (!each.asked) {
                violation("the project " + each.container.digits +
                          " was locked under its IDE unasked");
            }
            each.taken = false;
            each.who = Who::Nobody;
        }
    }
    if (held_ && logind_->open_locks("sleep") == 0) {
        held_ = false;
        for (const Project& each : projects_) {
            if (each.owed && prompt_ && is_unlocked(each) && is_mounted(each)) {
                violation("the delay lock went with the project " + each.container.digits +
                          " open");
            }
        }
    }
    // One round of endings may have been under way as the lock was given up.
    if (endings_when_given_up_ >= 0 && shared_->endings > endings_when_given_up_ + 1) {
        violation("a lock that was given up goes on ending programs");
    }
}

bool RandomTest::wait(const std::function<bool()>& done, int ms) {
    bool held = false;
    iterate_until(
        [&] {
            look();
            held = done();
            return held || !wrong_.empty();
        },
        ms);
    return held;
}

void RandomTest::pass(int ms) {
    wait([] { return false; }, ms);
}

bool RandomTest::is_unlocked(const Project& each) const { // not another by its device's name
    const vermilion::GuardContainer& container = each.container;
    if (each.number == 0 || !fake_->has(container.cleartext)) {
        return false;
    }
    // Asked of the fake itself, not through udisks, which may be away.
    return fake_->device_number(container.cleartext) == each.number;
}

bool RandomTest::is_mounted(const Project& each) const {
    const auto points = LockTest::client_->mount_points(each.container.cleartext);
    return points.is_ok() && !points.value().empty();
}

bool RandomTest::is_watched(const Project& each) const {
    const std::vector<std::string> watched = service_->watched();
    return std::find(watched.begin(), watched.end(), each.container.digits) != watched.end();
}

void RandomTest::lock_by_hand(Project& each) {
    if (!is_unlocked(each)) {
        return;
    }
    LockTest::client_->unmount(each.container.cleartext);
    LockTest::client_->lock(each.container.loop);
}

bool RandomTest::open_by_hand(Project& each) {
    look();            // what became of the opening before
    each.owed = false; // what is opened, or mounted again, after Prepare may come too late
    if (away_) {
        return false;
    }
    vermilion::GuardContainer& container = each.container;
    if (is_unlocked(each)) {
        if (!is_mounted(each)) {
            LockTest::client_->mount(container.cleartext);
        }
        return is_unlocked(each) && is_mounted(each);
    }
    const auto loop = LockTest::client_->loop_setup(each.fd);
    const auto clear = loop ? LockTest::client_->unlock(loop.value(), fake_udisks::kPassphrase)
                            : vermilion::UdisksResult<std::string>(loop.error());
    if (!clear) { // the guard may be detaching the loop's number from the opening before
        return false;
    }
    LockTest::client_->set_autoclear(loop.value(), true);
    LockTest::client_->format_ext4(clear.value(), container.digits, container.fs_uuid);
    LockTest::client_->mount(clear.value());
    container.loop = loop.value();
    container.cleartext = container.filesystem = clear.value();
    each.number = fake_->device_number(clear.value());
    each.who = Who::Nobody; // another opening, which no IDE has told of
    each.taken = each.asked = false;
    return is_unlocked(each) && is_mounted(each);
}

void RandomTest::serve_session() {
    logind_->add_session({"2", static_cast<guint32>(::getuid()), "user", "x11", 0, false}, false);
    logind_->set_session_of(static_cast<guint32>(::getpid()), "2");
}

void RandomTest::start_guard() {
    service_ = std::make_unique<vermilion::GuardService>(setup_, services());
    if (!service_->start()) {
        violation("no start");
    }
}

void RandomTest::set_up_run() {
    trace_.clear();
    wrong_.clear();
    log_.clear();
    mine_id_.clear();
    asked_ide_ = Who::Nobody;
    idles_ = chance(35);
    prompt_ = chance(50);
    away_ = slept_ = sleeping_ = held_ = logged_out_ = left_ = false;
    endings_when_given_up_ = -1;
    for (Project& each : projects_) {
        each.who = Who::Nobody;
        each.taken = each.asked = each.locking = each.failed = each.owed = false;
    }
    answer_ = true;
    last_serial_ = 0;
    shared_ = std::make_shared<Shared>();
    tools_ = std::make_shared<FakeLockTools>();
    setup_.tools = tools_->tools();
    // The scan as the guard makes it: of two programs, one whose look hangs now and then.
    const auto start = [shared = shared_, find = setup_.tools.find_users](const auto& devices) {
        vermilion::DriveScan scan{{1, 2}, [shared, find, devices](pid_t pid, const auto&) {
                                      while (pid == 1 && shared->hangs) {
                                          g_usleep(1000);
                                      }
                                      return pid == 1 ? vermilion::DriveUsers()
                                                      : find(devices, false).value();
                                  }};
        return vermilion::Result<vermilion::DriveScan>::ok(scan);
    };
    setup_.tools.find_users = [finder = std::make_shared<vermilion::DriveFinder>(
                                   start, vermilion::DriveFinderTimes{40, 20, 400, 200})](
                                  const auto& devices, bool hurried) {
        return finder->find(devices, hurried);
    };
    setup_.tools.end_users = [shared = shared_, end = setup_.tools.end_users](const auto& users,
                                                                              int grace_ms) {
        ++shared->endings;
        if (shared->slow) {
            g_usleep(30 * 1000);
        }
        return end(users, grace_ms);
    };
    setup_.tools.end_ide = [shared = shared_](int pidfd, int) {
        shared->wrongly_ended += pid_of(pidfd) == ::getpid() && !shared->may_end ? 1 : 0;
        return true;
    };
    vermilion::GuardTimes times;
    times.answer_ms = 40;
    times.sleep_answer_ms = prompt_ ? 2000 : 40;
    times.sleep_unknown_ms = times.sleep_answer_ms;
    times.login_grace_ms = chance(50) ? 20 : 150;
    times.login_find_ms = 100;
    // Now and then longer than sleep waits for what is not known yet, as the real one is.
    times.login_recheck_ms = prompt_ && chance(25) ? 3000 : 30;
    times.ide_left_ms = 40;
    times.input_store_ms = 50;
    times.session_ask_ms = 20;
    times.schedule_speed = idles_ ? 5000 : 1; // 5 lock minutes in 60 ms
    times.countdown_look_ms = 2;
    times.setting_wait_ms = 20;
    times.lock = {5, 5, 40, 5, 300, 2, 60};
    setup_.times = times;
    serve_session();
    logind_->set_state("2", "active");
    did(std::string(idles_ ? "idle time passes" : "the person is there") +
        (prompt_ ? ", all answer" : ""));
    start_guard();
    pass(pick(10));
}

void RandomTest::clean_up() {
    if (sleeping_) {
        logind_->prepare("PrepareForSleep", false);
    }
    child_.reset();
    client_.reset();
    service_.reset();
    shared_->hangs = false;
    sessions_.push_back("2");
    for (const std::string& each : sessions_) {
        logind_->remove_session(each);
    }
    sessions_.clear();
    if (away_) {
        fake_->take_name();
    }
    fake_->forget();
    iterate_for(5);
    for (Project& each : projects_) {
        lock_by_hand(each);
    }
}

} // namespace guard_test
