// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// The crash record checked as it arrives from the IDE's crash pipe.

#include "project/crash_record.h"

#include <algorithm>
#include <cstring>
#include <iterator>
#include <string>

namespace vermilion {

namespace {

Result<CrashRecord> refused(const std::string& reason) {
    return Result<CrashRecord>::err(Error{"Refused a crash record: " + reason});
}

} // namespace

Result<CrashRecord> parse_crash_record(std::string_view bytes) {
    if (bytes.size() != sizeof(CrashRecord)) {
        return refused("it is " + std::to_string(bytes.size()) + " bytes, not " +
                       std::to_string(sizeof(CrashRecord)));
    }
    CrashRecord record;
    std::memcpy(&record, bytes.data(), sizeof record);
    if (std::memcmp(record.magic, kCrashMagic, sizeof kCrashMagic) != 0) {
        return refused("it does not start with the crash record's mark");
    }
    if (record.version != kCrashVersion) {
        return refused("its version is " + std::to_string(record.version) + ", not 1");
    }
    if (record.frame_count > kCrashFrames) {
        return refused("it holds " + std::to_string(record.frame_count) + " frames, not 0 to 64");
    }
    if (std::find(std::begin(kCrashSignals), std::end(kCrashSignals), record.signal) ==
        std::end(kCrashSignals)) {
        return refused("its signal " + std::to_string(record.signal) +
                       " is not one the handler catches");
    }
    return Result<CrashRecord>::ok(record);
}

} // namespace vermilion
