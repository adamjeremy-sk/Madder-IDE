// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's service under random orders of what can happen to it: two projects and two IDEs that
// come, open, close, answer late or never, leave and end; udisks that refuses, is busy or away;
// sleep, logout, idle time and a guard started again; and now and then an order that has gone wrong
// before. What must hold in every order is checked all the way and at the end.
//
// The suite plays the runs of a fixed list, to stay steady. New ones are for a person to play:
// VERMILION_RANDOM_RUNS=2000 plays that many, from a new seed, or from VERMILION_RANDOM_SEED=N when
// that is given; the seed alone plays one run again. A failure prints its seed and what was done.
// It may be the fault of the test's own model rather than the guard's: the trace tells. The time is
// real, so a seed gives the same acts but not always the same end: play it several times.

#include <gtest/gtest.h>
#include <unistd.h>

#include <cstdlib>
#include <iterator>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include "random_fixture.h"
#include "test_loop.h"

namespace guard_test {

namespace {

// The runs of the suite; 4, 11, 10, 23, 29 and 38 caught the faults of review 4 when put back.
constexpr unsigned kSuiteSeeds[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 15, 23, 29, 38};
constexpr int kSettleMs = 10000; // for what must come in the end; far more than it takes

const std::string kBusy = "org.freedesktop.UDisks2.Error.DeviceBusy";
const std::string kNotAuthorized = "org.freedesktop.UDisks2.Error.NotAuthorized";
const std::string kUnmount = "Filesystem.Unmount";
const std::string kLock = "Encrypted.Lock";

} // namespace

void RandomTest::register_mine() {
    if (client_ && !left_) {
        return; // it registers again by itself
    }
    did("the IDE registers");
    left_ = false;
    start_ide();
    sync();
    shared_->may_end = !answer_;
}

void RandomTest::leave() {
    did("the IDE unregisters");
    for (Project& each : projects_) {
        if (each.who == Who::Mine) {
            shared_->may_end = true; // it left with a project open
            each.who = Who::Nobody;
            each.taken = false;
        }
    }
    client_->unregister();
    left_ = true;
}

void RandomTest::tell_open(Project& each) {
    did("the IDE opens " + each.container.digits + " as " + each.container.cleartext);
    each.asked = each.asked && each.who != Who::Nobody; // else what it was asked for is over
    if (!client_->container_opened(each.container)) {
        lock_by_hand(each);
    } else if (each.who != Who::Child) { // else the guard refuses it
        each.who = Who::Mine;
    }
}

// Everything the IDE has sent so far has reached the guard.
void RandomTest::sync() {
    g_autoptr(GAsyncResult) result = nullptr;
    g_dbus_connection_call(
        ide_bus_, vermilion::kGuardBusName, vermilion::kGuardObjectPath, vermilion::kGuardInterface,
        "Ping", nullptr, nullptr, G_DBUS_CALL_FLAGS_NO_AUTO_START, 2000, nullptr,
        [](GObject*, GAsyncResult* answer, gpointer data) {
            *static_cast<GAsyncResult**>(data) = G_ASYNC_RESULT(g_object_ref(answer));
        },
        &result);
    iterate_until([&result] { return result != nullptr; }, 5000);
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(ide_bus_, result, nullptr);
}

void RandomTest::answers_again() {
    answer_ = true;
    if (mine()) { // one that left has nothing to say
        if (last_serial_ != 0) {
            client_->answer(last_serial_);
        }
        sync();
        shared_->may_end = false;
    }
}

void RandomTest::prepare_sleep() {
    did("the computer prepares to sleep");
    slept_ = sleeping_ = true;
    held_ = logind_->open_locks("sleep") == 1;
    for (Project& each : projects_) {
        // One that a lock waits for may have been mounted again since, until its next look.
        each.owed = !away_ && is_unlocked(each) && !each.locking;
    }
    logind_->prepare("PrepareForSleep", true);
}

void RandomTest::wake() {
    did("the computer wakes up");
    sleeping_ = held_ = false;
    logind_->prepare("PrepareForSleep", false);
}

void RandomTest::one_more(Project& each) {
    const std::string& digits = each.container.digits;
    const int what = pick(9);
    if (what <= 3 && mine() && (each.who != Who::Child || each.taken) && open_by_hand(each)) {
        tell_open(each);
    } else if (what == 4 && mine() && each.who == Who::Nobody) {
        sync(); // not while the guard checks an opening told before, which this one could stand for
        if (service_->opening() == 0 && open_by_hand(each)) {
            did("the IDE opens " + digits + " with a wrong inode");
            vermilion::GuardContainer wrong = each.container;
            wrong.inode += 1;
            client_->container_opened(wrong);
            sync();
            wait([this] { return service_->opening() == 0; }, 1000);
            sync(); // the client forgets the digits only once it hears of the refusal
        }
    } else if (what == 5 && mine() && each.who == Who::Mine) {
        const bool locks = !away_ && chance(60);
        did("the IDE closes " + digits + (locks ? "" : " and leaves it unlocked"));
        each.who = Who::Nobody;
        each.taken = false;
        if (locks) {
            lock_by_hand(each);
        }
        client_->container_closed(digits);
    } else if (what == 6 && !away_ && is_unlocked(each) && (each.who != Who::Child || each.taken)) {
        did("another program locks " + digits);
        lock_by_hand(each);
        if (!is_unlocked(each)) { // udisks may refuse
            each.who = Who::Nobody;
            each.taken = false;
        }
    } else if (what == 7 && mine()) {
        leave();
    } else if (what == 8 && child_) {
        did("the child IDE ends");
        wait([this] { return child_->said().find('\n') != std::string::npos; }, 1000);
        for (Project& its : projects_) {
            if (its.who == Who::Child) {
                wait([&its] { return its.taken || its.who != Who::Child; }, 1000);
                if (!its.taken && its.who == Who::Child) { // the guard has not heard of it
                    lock_by_hand(its);
                }
                its.who = Who::Nobody;
                its.taken = false;
            }
        }
        child_.reset();
    } else if (what == 9 && !child_ && !prompt_ && (each.who == Who::Nobody || each.taken)) {
        sync(); // as for the wrong inode
        if (service_->opening() != 0 || !open_by_hand(each)) {
            return;
        }
        did("a child IDE opens " + digits);
        const bool refused = each.who != Who::Nobody;
        if (!refused) {
            each.who = Who::Child;
            each.asked = false;
        }
        child_ = std::make_unique<ChildIde>(test_bus::private_bus_address(bus_), each.container);
        if (refused) { // it hears so and leaves: it would claim it again from a new guard
            wait([this] { return child_->said().find("refused") != std::string::npos; }, 2000);
            child_.reset();
        }
    }
}

void RandomTest::the_world() {
    switch (pick(8)) {
    case 0:
        if (!prompt_) {
            did(answer_ ? "the IDE stops answering" : "the IDE answers again");
            if (answer_) {
                answer_ = false;
                shared_->may_end = true;
            } else {
                answers_again();
            }
        }
        break;
    case 1: {
        const int times = 1 + pick(3);
        const std::string& method = chance(50) ? kUnmount : kLock;
        const std::string& error = chance(50) ? kBusy : kNotAuthorized;
        did("udisks refuses " + method + " " + std::to_string(times) + " times: " + error);
        for (int i = 0; i < times; ++i) {
            fake_->fail_next(method, error, "no");
        }
        break;
    }
    case 2:
        did(away_ ? "udisks comes back" : "udisks goes away");
        away_ ? fake_->take_name() : fake_->drop_name();
        away_ = !away_;
        for (Project& each : projects_) {
            each.owed = false; // a lock that could not ask udisks waits, and sleep not for it
        }
        break;
    case 3:
        sleeping_ ? wake() : prepare_sleep();
        break;
    case 4:
        did("a session comes");
        sessions_.push_back("c" + std::to_string(sessions_.size()));
        new_session(sessions_.back());
        break;
    case 5:
        if (!sleeping_) {
            did("the guard starts again");
            shared_->may_end = !answer_;
            endings_when_given_up_ = -1;
            asked_ide_ = Who::Nobody;
            mine_id_.clear(); // the new guard counts from 1 again
            for (Project& each : projects_) {
                each.taken = each.locking = each.asked = false; // told again
            }
            service_.reset();
            start_guard();
        }
        break;
    case 6:
        if (mine() && !logged_out_ && chance(50)) {
            did("the session ends");
            logged_out_ = true;
            logind_->remove_session("2");
            serve_session(); // it stays, closing, while its IDE lives
            logind_->set_state("2", "closing");
        }
        break;
    default: {
        const char* names[] = {"", "stubborn", "Xorg", "one that does not answer"};
        const std::string name = names[pick(3)];
        did("programs that hold the drives: " + (name.empty() ? "none" : name));
        shared_->hangs = shared_->hangs || name == names[3];
        std::vector<vermilion::DriveUser> users;
        if (!name.empty() && name != names[3]) {
            users.push_back({7001, name, 1, vermilion::kHoldFile});
        }
        tools_->set_scans({fake_scan(users)});
        break;
    }
    }
}

// The orders that went wrong before, each with the rest of the run around it.
void RandomTest::an_order(Project& each) {
    register_mine();
    const bool sleeps = chance(20);
    if (away_ || !answer_ || !mine() || each.who == Who::Child ||
        (sleeps && (sleeping_ || each.locking || each.who != Who::Nobody)) || !open_by_hand(each)) {
        return;
    }
    if (sleeps) { // sleep comes before the IDE has told of it (R4-2, R4-6)
        did("an order: " + each.container.digits + " unlocked and not told of, sleep");
        return prepare_sleep();
    }
    tell_open(each);
    if (!wait([&each] { return each.taken || each.who != Who::Mine; }, 1000) || !each.taken) {
        return;
    }
    switch (pick(2)) {
    case 0: // its failed lock waits while the project is opened once more (R4-1)
        did("an order: a refused lock, locked elsewhere, opened again");
        fake_->forget();
        for (int i = 0; i < vermilion::kLockStarts; ++i) {
            fake_->fail_next(kUnmount, kNotAuthorized, "no");
        }
        leave();
        wait([&each] { return each.failed; }, 300);
        fake_->forget();
        lock_by_hand(each);
        // Opened again with nobody told, it is locked because the old lock finds itself gone.
        if (!each.failed || !each.locking || chance(70)) {
            register_mine();
        }
        if (open_by_hand(each) && mine()) {
            tell_open(each);
        }
        pass(60);
        break;
    case 1: // the IDE leaves and comes back while its old lock finds the drive busy (R4-3)
        did("an order: the IDE leaves and comes back, the drive is busy");
        fake_->forget();
        fake_->fail_next(kUnmount, kBusy, "busy");
        for (int i = 0; i < 6; ++i) {
            fake_->fail_next(kLock, kBusy, "busy");
        }
        leave();
        wait([&each] { return each.locking; }, 1000);
        register_mine();
        pass(120);
        fake_->forget();
        break;
    default: // it opens the project again while the old lock ends programs (R4-8)
        did("an order: the IDE opens the project again while its lock ends programs");
        shared_->slow = true;
        tools_->set_scans({fake_scan({{7001, "stubborn", 1, vermilion::kHoldFile}})});
        leave();
        wait([this] { return shared_->endings > 0; }, 200);
        register_mine();
        if (open_by_hand(each)) {
            tell_open(each);
        }
        pass(100);
        shared_->slow = false;
        tools_->set_scans({});
        break;
    }
}

void RandomTest::act() {
    Project& each = projects_[chance(65) ? 0 : 1];
    const int what = pick(99);
    if (what < 15) {
        register_mine();
    } else if (what < 60) {
        one_more(each);
    } else if (what < 82) {
        the_world();
    } else {
        an_order(each);
    }
}

void RandomTest::end_run() {
    did("all is well again");
    if (away_) {
        fake_->take_name();
        away_ = false;
    }
    fake_->forget();
    tools_->set_scans({});
    if (!answer_) {
        answers_again();
    }
    if (sleeping_) {
        if (!wait([this] { return !held_; }, kSettleMs)) {
            violation("the delay lock is held with nothing left to wait for");
        }
        wake();
    }
    const auto is_settled = [this](const Project& each) {
        const bool there = each.who == Who::Child ? child_ != nullptr : mine() && !logged_out_;
        return !is_unlocked(each) || (each.taken && there && is_watched(each) && !idles_);
    };
    const bool settled = wait(
        [&] {
            const bool open = is_unlocked(projects_[0]) || is_unlocked(projects_[1]);
            return is_settled(projects_[0]) && is_settled(projects_[1]) &&
                   (!open || service_->lock_jobs() == 0);
        },
        kSettleMs);
    for (const Project& each : projects_) {
        if (!settled && !is_settled(each)) {
            violation("the project " + each.container.digits + " stays unlocked: " +
                      (each.taken ? "taken, " : "") + (is_watched(each) ? "watched, " : "") +
                      std::to_string(service_->lock_jobs()) + " locks");
        }
    }
    if (!settled) {
        violation("a lock does not end");
    }
    pass(10);
    if (shared_->wrongly_ended != 0) {
        violation("an IDE that answers was ended");
    }
}

bool RandomTest::play(unsigned seed) {
    random_.seed(seed);
    const GLogFunc before = g_log_set_default_handler(
        [](const char*, GLogLevelFlags level, const char* message, gpointer self) {
            auto* test = static_cast<RandomTest*>(self);
            test->hear(message);
            if ((level & (G_LOG_LEVEL_CRITICAL | G_LOG_LEVEL_WARNING)) != 0) {
                test->violation("GLib complains");
            }
        },
        this);
    set_up_run();
    for (int left = 3 + pick(10); left > 0 && wrong_.empty(); --left) {
        act();
        pass(chance(40) ? 0 : pick(chance(12) ? 80 : 12));
    }
    if (wrong_.empty()) {
        end_run();
    }
    clean_up();
    g_log_set_default_handler(before, nullptr);
    if (!wrong_.empty()) {
        ADD_FAILURE() << "VERMILION_RANDOM_SEED=" << seed << ": " << wrong_ << "\n" << trace_;
    }
    if (g_getenv("VERMILION_RANDOM_SHOW") != nullptr) {
        std::printf("%s", trace_.c_str());
    }
    return wrong_.empty();
}

TEST_F(RandomTest, KeepsItsPromisesInAnyOrder) {
    const char* one = g_getenv("VERMILION_RANDOM_SEED");
    const char* many = g_getenv("VERMILION_RANDOM_RUNS");
    std::vector<unsigned> seeds(std::begin(kSuiteSeeds), std::end(kSuiteSeeds));
    if (one != nullptr || many != nullptr) {
        seeds.resize(many != nullptr ? static_cast<std::size_t>(std::strtoul(many, nullptr, 10))
                                     : 1);
        std::iota(seeds.begin(), seeds.end(),
                  one != nullptr ? static_cast<unsigned>(std::strtoul(one, nullptr, 10))
                                 : std::random_device()());
        std::printf("the first seed is %u\n", seeds.empty() ? 0 : seeds.front());
    }
    const gint64 start = g_get_monotonic_time();
    int played = 0;
    int failed = 0;
    for (const unsigned seed : seeds) {
        failed += play(seed) ? 0 : 1;
        ++played;
        if (failed == 5) {
            break;
        }
    }
    std::printf("%d runs in %.1f s, %d failed\n", played,
                static_cast<double>(g_get_monotonic_time() - start) / 1e6, failed);
}

} // namespace guard_test
