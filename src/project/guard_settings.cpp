// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The lock time of encrypted projects, read from settings.ini.

#include "project/guard_settings.h"

#include "core/settings_file.h"

namespace madder {

int usable_lock_minutes(int minutes) {
    if (minutes < kFewestLockMinutes || minutes > kMostLockMinutes) {
        return kDefaultLockMinutes;
    }
    return minutes;
}

int read_lock_minutes(const std::string& settings_path) {
    vermilion::SettingsFile file(settings_path);
    file.load();
    return usable_lock_minutes(
        file.get_int(kLockMinutesGroup, kLockMinutesKey, kDefaultLockMinutes));
}

} // namespace madder
