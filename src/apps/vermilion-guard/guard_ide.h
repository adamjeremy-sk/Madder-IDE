// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// One IDE the guard has registered: its process and crash pipe watched, its idle source, and the
// schedule that says when its encrypted projects lock for want of input.

#pragma once

#include <sys/types.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "apps/vermilion-guard/crash_reader.h"
#include "apps/vermilion-guard/guard_schedule.h"
#include "apps/vermilion-guard/ide_facts.h"
#include "apps/vermilion-guard/ide_process.h"
#include "apps/vermilion-guard/idle_choice.h"
#include "apps/vermilion-guard/input_store.h"
#include "apps/vermilion-guard/lock_steps.h"
#include "apps/vermilion-guard/one_shot.h"
#include "apps/vermilion-guard/pid_watch.h"
#include "apps/vermilion-guard/secure_lock.h"

namespace vermilion {

// The service's times: parameters so that tests can shorten them; the defaults are the real ones.
struct GuardTimes {
    int answer_ms = kAnswerDeadlineMs;            // for the IDE's Answer to LockNow
    int sleep_answer_ms = kSleepAnswerDeadlineMs; // the same at sleep and shutdown
    int sleep_unknown_ms = kSleepUnknownMs;       // then, for the checks that are out, in all
    int login_grace_ms = kLoginCheckGraceMs;      // before the first login check
    // A login check's find that has run longer (udisks does not answer) does not hold back the
    // next login check, which starts a find of its own; nor does a ContainerOpened's check (a disk
    // that does not answer) hold back the next of its IDE.
    int login_find_ms = 30000;
    // A login check comes this long after something that may have left a project unlocked with no
    // IDE watching it (a ContainerOpened refused, an IDE's end); and while an IDE is registered,
    // an unlocked container that nobody claims is locked once it was found so for this long (R3-9).
    int login_recheck_ms = 10000;
    // An IDE that unregistered with a project open has this long to let go of its drive.
    int ide_left_ms = kAnswerDeadlineMs;
    int session_ask_ms = 1000;          // before logind is asked for an IDE's session again
    int input_store_ms = kInputStoreMs; // between two writes of the input store
    // How many times faster than the monotonic clock the schedule's clock runs: 1 in the guard;
    // the tests let its minutes pass in milliseconds.
    int schedule_speed = 1;
    // How long a check waits for the setting to be read (S3b-1).
    int setting_wait_ms = 2000;
    // While a countdown shows, the last input is looked at this often, so that input from the idle
    // source ends it at once.
    int countdown_look_ms = 1000;
    SecureLockTimes lock;
};

// A source's last input counts only when it is later than this after the source started: what
// the sources give at their start (their start time, or Wayland's notice's first second) is not
// input (R1d-5).
inline constexpr std::int64_t kSourceStartUs = 1000 * 1000;

// Makes the idle source of `kind` for the IDE `ide`, not yet started.
using IdleMaker = std::function<std::unique_ptr<IdleSource>(IdleKind kind, const GuardIde& ide)>;

// Reads the lock minutes of the settings file at `path` (read_lock_minutes()) and gives them to
// `answer` on the caller's main loop, later, or never when the file does not answer (a home on a
// network mount that is gone). Null: read_lock_minutes() on a worker.
using MinutesReader =
    std::function<void(const std::string& path, std::function<void(int minutes)> answer)>;

// What a watched IDE tells the service, each on the main loop.
struct WatchedIdeEvents {
    std::function<void(const ScheduleAct& act)> act; // carry out the schedule's act
    // The IDE's process ended, with the last whole record of its crash pipe when one came. The
    // service may destroy the IDE inside it.
    std::function<void(const std::optional<CrashRecord>& crash)> ended;
    // The last input as counted at a check (monotonic microseconds), for the input store.
    std::function<void(std::int64_t last_input_us)> input;
    std::function<bool()> screen_locked; // the IDE's session's screen is locked now
};

// A lock the guard asked the IDE to get ready for (LockNow), until it answers or its time is up.
struct AskedLock {
    LockReason reason = LockReason::Idle;
    std::uint32_t serial = 0;
    // What it has open is locked after it; false: LockNow only goes before the end of a lock that
    // runs already (GuardService::take_over()).
    bool all = true;
    OneShot deadline;
};

// One registered IDE, on the main loop. start() watches its pidfd, reads its crash pipe and starts
// its idle source (the first of idle_kinds_to_try() that starts, made by the maker). While it has
// a project open (watch_idle()), its schedule is checked at next_check() and whenever its input,
// its work or its screen's lock changes. The last input it counts is the latest of: the baseline
// (the stored last input of its session, or the time it registered), its own Activity, and its
// source's input from kSourceStartUs after the source started; where KWin's notice is used, no
// later than kde_notice_last_input_us() allows. The lock minutes are read (`read`) when
// it opens a project, then before each check its timer brings while it only watches, so that a
// countdown goes by the setting of that moment (S3b-2), and every kScheduleCheckUs whatever input
// comes meanwhile. Such a check waits for the read, setting_wait_ms at most, then goes on with the
// last value, and another comes with the read's. While a read is out no other is asked or waited
// for; once it is still out when the next is due, the sooner of the last value and
// kDefaultLockMinutes counts (R2-3). Not copyable.
class WatchedIde {
public:
    WatchedIde(std::string id, std::string sender, GuardIde ide, GuardFd crash_pipe, IdleMaker make,
               GuardTimes times, WatchedIdeEvents events, MinutesReader read = {});
    ~WatchedIde();
    WatchedIde(const WatchedIde&) = delete;
    WatchedIde& operator=(const WatchedIde&) = delete;

    void start();

    const std::string& id() const { return id_; }
    const std::string& sender() const { return sender_; } // its unique name on the bus
    const GuardIde& ide() const { return ide_; }
    pid_t pid() const { return static_cast<pid_t>(ide_.pid); }
    int pidfd() const { return pid_watch_ ? pid_watch_->pidfd() : -1; }

    // The baseline: the last input of its session as the store kept it.
    void set_baseline(std::int64_t last_input_us);
    void activity(); // the IDE had input now
    void set_work(bool running);
    // A project opened (true) or the last one went (false): a new schedule (also in place of one
    // spent by a lock), or none.
    void watch_idle(bool open);
    // Checks the schedule now, if there is one.
    void check();
    // The schedule shows a countdown: CountdownCancelled is due when the last project goes.
    bool counting_down() const;
    // The last input it counts at `now_us`, monotonic.
    std::int64_t last_input_us(std::int64_t now_us) const;

    IdeFacts facts;                     // read at the registration
    bool facts_read = false;            // off the main loop: they come a little later
    std::int64_t registered_us = 0;     // monotonic
    OneShot ask_session;                // logind is asked again for its session
    std::optional<std::string> session; // the id of its logind session, once known
    bool logged_out = false; // its session ended or is closing: what it opens is locked at once
    std::map<std::string, GuardContainer> containers; // open and checked, by their digits
    std::optional<AskedLock> asked;                   // LockNow sent, not yet answered
    std::shared_ptr<IdeProcess> process;              // what it said, for all its locks
    std::uint64_t countdowns = 0;                     // Countdown acts so far

private:
    void read_then_check(); // now, and again every kScheduleCheckUs
    void arm(std::int64_t now_us);

    std::string id_;
    std::string sender_;
    GuardIde ide_;
    GuardTimes times_;
    WatchedIdeEvents events_;
    IdleMaker make_;
    MinutesReader read_;
    CrashReader crash_;
    std::unique_ptr<PidWatch> pid_watch_;
    std::unique_ptr<IdleChooser> chooser_;
    std::int64_t source_started_us_ = 0;
    std::int64_t baseline_us_ = 0;
    std::optional<std::int64_t> own_input_us_;
    bool work_ = false;
    int minutes_ = kDefaultLockMinutes; // the last value read
    bool reading_ = false;              // a read of the setting is out
    bool read_late_ = false;            // and it was out already when the next was due
    OneShot read_timer_;                // the next read
    OneShot setting_wait_;              // running while the checks wait for a read
    std::optional<GuardSchedule> schedule_;
    OneShot timer_;
    std::shared_ptr<char> alive_ = std::make_shared<char>();
};

} // namespace vermilion
