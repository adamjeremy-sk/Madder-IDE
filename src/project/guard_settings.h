// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The guard's fixed times, and the lock time of encrypted projects: the one setting that both the
// IDE and the guard read from settings.ini.

#pragma once

#include <string>

namespace vermilion {

// The setting's group and key in the shared settings.ini (SettingsFile::default_path()).
inline constexpr const char* kLockMinutesGroup = "encrypted";
inline constexpr const char* kLockMinutesKey = "lock_minutes";

// The minutes without input after which an open encrypted project locks, when the setting is
// missing or holds a value that cannot be used.
inline constexpr int kDefaultLockMinutes = 5;

// The fewest and the most minutes the setting may hold. There is no 0 and no "never": Vermilion
// offers no option that weakens the protection.
inline constexpr int kFewestLockMinutes = 1;
inline constexpr int kMostLockMinutes = 60;

// How long the IDE counts down before an idle lock, naming the programs that will be ended.
inline constexpr int kCountdownMs = 30 * 1000;

// How long work (a build, the agent, a terminal) may keep a project open without any input before
// it is cut off and the project locks: 12 hours.
inline constexpr int kWorkLimitMs = 12 * 60 * 60 * 1000;

// How long the guard waits for the IDE to answer LockNow (it saves its recovery copies inside the
// container first) before it treats the IDE like any other program that holds the drive.
inline constexpr int kAnswerDeadlineMs = 5 * 1000;

// The same at sleep and shutdown, which logind holds off for about 5 seconds only.
inline constexpr int kSleepAnswerDeadlineMs = 1500;

// How long the guard waits for the screen to lock after it asked logind to lock it. When it has
// not locked by then, the IDE covers its window instead.
inline constexpr int kScreenLockConfirmMs = 5 * 1000;

// How long a program that holds the drive is given to quit after SIGTERM before it gets SIGKILL,
// at an idle lock, a logout or when the IDE crashed.
inline constexpr int kEndGraceMs = 3 * 1000;

// The same at sleep and shutdown. After either grace the kernel gets 1 second more to end the
// programs that got SIGKILL: kKernelGraceMs in the guard's program_ending.h.
inline constexpr int kSleepEndGraceMs = 1000;

// The guard's times at sleep and shutdown. logind waits kLogindDelayMs for a delay lock
// (InhibitDelayMaxSec's default), and all of a lock has to fit:
//   the IDE's answer (kSleepAnswerDeadlineMs)                                1.5 s
//   the scan for the programs that hold the drive (kSleepScanMs)             2.5 s
//   the end of those that quit when asked, the unmount and the Lock          1.0 s
// The scan comes once before the unmount: one that is cut short, and the look for what still holds
// the drive after the endings, go on after it.
inline constexpr int kLogindDelayMs = 5 * 1000;
inline constexpr int kAfterSleepScanMs = 1000;
inline constexpr int kSleepScanMs = kLogindDelayMs - kSleepAnswerDeadlineMs - kAfterSleepScanMs;
// What is not known yet (an opening being checked, the login check's find) is waited for as long as
// logind waits, but for half a second to release the lock in: nothing is won by letting it go
// sooner (S3d-2).
inline constexpr int kSleepUnknownMs = kLogindDelayMs - 500;

// How long the guard waits after its start for the IDEs to register again, before its login check
// locks the containers of this person that no IDE has registered.
inline constexpr int kLoginCheckGraceMs = 10 * 1000;

// How long the IDE waits after the guard has left the session bus before it locks its open
// encrypted projects itself.
inline constexpr int kGuardGoneMs = 10 * 1000;

// `minutes` when it is from kFewestLockMinutes to kMostLockMinutes; any other value gives
// kDefaultLockMinutes, the setting's rule.
int usable_lock_minutes(int minutes);

// The lock time in minutes from [encrypted] lock_minutes of the settings file at `settings_path`,
// read through SettingsFile, so within kSettingsFileLimit. Anything that cannot be used gives
// kDefaultLockMinutes: no file, a file it cannot read, damaged or too large, no key, a value that
// is not a whole number, or a number outside 1 to 60. As GLib reads whole numbers, a number
// followed by a blank and more text ("12 minutes") reads as that number. It never fails and never
// writes. The guard reads it again before each check of its schedule; the schedule fixes the lock
// time when its countdown starts, so a change made during a countdown counts from the next one.
// It reads the file on the calling thread, as SettingsFile does: the main thread.
int read_lock_minutes(const std::string& settings_path);

} // namespace vermilion
