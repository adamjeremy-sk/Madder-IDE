// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The scan for a drive's users on threads of its own, each given up when it hangs.

#include "apps/vermilion-guard/drive_finder.h"

#include <glib.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <utility>

namespace vermilion {

namespace {

using Clock = std::chrono::steady_clock;

// The entry of `hung` for a scan that hangs while it lists the processes.
constexpr pid_t kListing = 0;

// How long what a scan saw that was cut short counts for the next one.
constexpr std::chrono::seconds kPartCounts(30);

std::int64_t now_us() {
    return std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch())
        .count();
}

void add(DriveUsers& all, const DriveUsers& one) {
    all.users.insert(all.users.end(), one.users.begin(), one.users.end());
    all.others += one.others;
    all.hidden += one.hidden;
}

} // namespace

// What scans of the same devices that were cut short have seen, one after another.
struct DriveFinder::Part {
    std::set<pid_t> seen;
    // The users found among those. They are looked at once more, last, and count as they were found
    // when there is no time for it.
    std::map<pid_t, DriveUser> users;
    int others = 0;
    int hidden = 0;
    Clock::time_point at;
};

struct DriveFinder::Shared {
    Start start;
    std::mutex mutex;     // of all below, and of every Scan
    std::set<pid_t> hung; // looks that are silent for longer than they may
    std::map<std::vector<dev_t>, Part> parts;
};

struct DriveFinder::Scan {
    std::vector<dev_t> devices;
    std::condition_variable changed;
    std::optional<Result<DriveScan>> plan; // changed no more once it is there
    Part part;                             // from the scans before
    std::vector<pid_t> pids;               // to be looked at: those not seen before come first
    std::size_t unseen = 0;                // how many of them were not
    std::size_t next = 0;                  // the one after the one being looked at
    std::optional<pid_t> at = kListing;    // that one; none between two
    std::atomic<std::int64_t> heard_us{now_us()}; // when its look last went on
    std::atomic<int> walker{0}; // the thread that goes on; the ones before it hang
    std::set<int> given_up;     // those
    DriveUsers found;
    bool done = false;
    bool over = false; // the caller has gone on without it
};

DriveFinder::DriveFinder(Start start, DriveFinderTimes times)
    : shared_(std::make_shared<Shared>()), times_(times) {
    shared_->start = std::move(start);
}

DriveFinder::~DriveFinder() = default;

void DriveFinder::walk(const std::shared_ptr<Shared>& shared, const std::shared_ptr<Scan>& scan,
                       int walker) {
    std::unique_lock<std::mutex> held(shared->mutex);
    if (!scan->plan) {
        held.unlock();
        Result<DriveScan> plan = shared->start(scan->devices);
        held.lock();
        scan->plan = std::move(plan);
        scan->at.reset();
        if (scan->over) {
            shared->hung.erase(kListing);
            return;
        }
        for (const pid_t pid : *scan->plan ? scan->plan->value().pids : std::vector<pid_t>()) {
            if (scan->part.seen.count(pid) == 0) {
                scan->pids.push_back(pid);
            }
        }
        scan->unseen = scan->pids.size();
        for (const auto& [pid, user] : scan->part.users) {
            scan->pids.push_back(pid);
        }
    }
    const Result<DriveScan>& plan = *scan->plan;
    while (scan->walker == walker && !scan->over) {
        if (!plan || scan->next == scan->pids.size()) {
            scan->done = true;
            break;
        }
        const pid_t pid = scan->pids[scan->next++];
        if (shared->hung.count(pid) != 0) {
            ++scan->found.hidden;
            scan->part.seen.insert(pid);
            continue;
        }
        scan->at = pid;
        scan->heard_us = now_us();
        held.unlock();
        const DriveUsers one = plan.value().look(pid, [&scan, walker] {
            if (scan->walker == walker) {
                scan->heard_us = now_us();
            }
        });
        held.lock();
        if (scan->given_up.count(walker) != 0) { // and counted as hidden
            shared->hung.erase(pid);
            scan->found.hidden -= scan->over ? 0 : 1;
        } else if (scan->walker == walker) {
            scan->at.reset();
        }
        if (!scan->over) {
            scan->part.seen.insert(pid);
            scan->part.users.erase(pid);
            for (const DriveUser& user : one.users) {
                scan->part.users.emplace(pid, user);
            }
            add(scan->found, one);
        }
    }
    held.unlock();
    scan->changed.notify_all();
}

bool DriveFinder::walk_on(const std::shared_ptr<Shared>& shared,
                          const std::shared_ptr<Scan>& scan) {
    struct Walk {
        std::shared_ptr<Shared> shared;
        std::shared_ptr<Scan> scan;
        int walker;
    };
    auto* walk_data = new Walk{shared, scan, scan->walker};
    GThread* thread = g_thread_try_new(
        "drive-users",
        [](gpointer data) -> gpointer {
            const std::unique_ptr<Walk> own(static_cast<Walk*>(data));
            walk(own->shared, own->scan, own->walker);
            return nullptr;
        },
        walk_data, nullptr);
    if (thread == nullptr) {
        delete walk_data;
        return false;
    }
    g_thread_unref(thread); // it ends by itself, or hangs: nothing waits for it
    return true;
}

Result<DriveUsers> DriveFinder::find(const std::vector<dev_t>& devices, bool hurried) {
    const std::chrono::milliseconds silence(hurried ? times_.sleep_silence_ms : times_.silence_ms);
    const Clock::time_point end =
        Clock::now() + std::chrono::milliseconds(hurried ? times_.sleep_scan_ms : times_.scan_ms);
    const auto scan = std::make_shared<Scan>();
    scan->devices = devices;
    std::unique_lock<std::mutex> held(shared_->mutex);
    const auto part = shared_->parts.find(devices);
    if (part != shared_->parts.end() && Clock::now() - part->second.at < kPartCounts) {
        scan->part = part->second;
        scan->found.others = part->second.others;
        scan->found.hidden = part->second.hidden;
    }
    const auto may_go_on = [&] {
        return shared_->hung.size() < kMostHungLooks && shared_->hung.count(kListing) == 0;
    };
    bool walks = may_go_on() && walk_on(shared_, scan);
    while (walks && !scan->done && Clock::now() < end) {
        // The listing has the scan's whole time: nothing can go on without it.
        const bool looks = scan->at && *scan->at != kListing;
        const Clock::time_point heard{std::chrono::duration_cast<Clock::duration>(
            std::chrono::microseconds(scan->heard_us.load()))};
        const Clock::time_point due = (looks ? heard : Clock::now()) + silence;
        if (Clock::now() < due) {
            scan->changed.wait_until(held, std::min(end, due));
            continue;
        }
        shared_->hung.insert(*scan->at); // its thread takes it out when the look returns
        scan->part.seen.insert(*scan->at);
        ++scan->found.hidden;
        scan->at.reset();
        scan->given_up.insert(scan->walker++);
        walks = may_go_on() && walk_on(shared_, scan);
    }
    scan->over = true;
    if (scan->at == kListing && walks) {
        shared_->hung.insert(kListing);
    }
    if (scan->plan && !*scan->plan) {
        return Result<DriveUsers>::err(scan->plan->error());
    }
    if (!walks && !scan->done) { // the rest cannot be looked at, now or in the next scan
        g_message("Too many programs do not let themselves be looked at: a scan for the drive's "
                  "programs ended early");
        ++scan->found.hidden;
        scan->done = true;
    }
    const std::size_t looked = scan->next - (scan->at ? 1 : 0);
    if (!scan->done && scan->plan && looked >= scan->unseen) { // only users seen before are left
        for (std::size_t i = looked; i < scan->pids.size(); ++i) {
            const auto user = scan->part.users.find(scan->pids[i]);
            if (user != scan->part.users.end()) {
                scan->found.users.push_back(user->second);
            }
        }
        scan->done = true;
    }
    shared_->parts.erase(devices);
    if (!scan->done) {
        scan->part.others = scan->found.others;
        scan->part.hidden = scan->found.hidden;
        scan->part.at = Clock::now();
        shared_->parts[devices] = scan->part;
    }
    scan->found.complete = scan->done;
    return Result<DriveUsers>::ok(scan->found);
}

} // namespace vermilion
