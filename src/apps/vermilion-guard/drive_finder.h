// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The scan for a drive's users with a limit of time: a process or a file that does not answer (a
// file on a network file system whose server is gone) never holds a lock.

#pragma once

#include <sys/types.h>

#include <functional>
#include <memory>
#include <vector>

#include "apps/vermilion-guard/drive_users.h"
#include "core/result.h"
#include "project/guard_settings.h"

namespace vermilion {

// The times of a scan: parameters so that tests can shorten them; the defaults are the real ones.
struct DriveFinderTimes {
    // How long one step of a look may be silent before its process is passed over. Never a limit
    // on work: a look that goes on has as long as it takes.
    int silence_ms = 1000;
    int sleep_silence_ms = 200; // the same at sleep and shutdown
    // Then a scan is cut short, though it goes on finding, and what it found is used; the next one
    // goes on with the rest. At sleep it is what logind's delay leaves (kSleepScanMs).
    int scan_ms = 5000;
    int sleep_scan_ms = kSleepScanMs;
};

// The most looks that may hang at once, each with a thread of its own, in all the scans of a finder
// together. Once as many do, a scan ends there, which the log says: far more than a desktop has
// programs on one dead share.
inline constexpr std::size_t kMostHungLooks = 64;

// Finds the drive's users on threads of its own, for all the locks of the guard, from any thread. A
// scan looks at one process after another; one with a step that is silent for too long is left to
// its thread and counted as `hidden` (a process Vermilion cannot look into), and another thread
// goes on after it. Later scans pass it over, so it costs its time once, until its look returns;
// one that returns while its scan still runs counts. A scan that is cut short is not `complete`:
// the next one of the same devices, if it comes soon, looks at the processes that were not seen and
// again at those found, and is then complete for both (S3d-1). It touches nothing else that could
// wait. Not copyable.
class DriveFinder {
public:
    // Begins a scan (start_drive_scan()): the processes there are, and how to look at each.
    using Start = std::function<Result<DriveScan>(const std::vector<dev_t>& devices)>;

    explicit DriveFinder(Start start, DriveFinderTimes times = {});
    ~DriveFinder(); // the threads that hang go on with what they hold
    DriveFinder(const DriveFinder&) = delete;
    DriveFinder& operator=(const DriveFinder&) = delete;

    // The users of `devices` (blocking, about the scan's time at most); `hurried`: as at sleep. An
    // error when the scan could not begin (find_drive_users()).
    Result<DriveUsers> find(const std::vector<dev_t>& devices, bool hurried);

private:
    struct Shared;
    struct Scan;
    struct Part;
    static void walk(const std::shared_ptr<Shared>& shared, const std::shared_ptr<Scan>& scan,
                     int walker);
    static bool walk_on(const std::shared_ptr<Shared>& shared, const std::shared_ptr<Scan>& scan);

    std::shared_ptr<Shared> shared_;
    DriveFinderTimes times_;
};

} // namespace vermilion
