// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the crash record's check: a whole record taken, and each way a record is refused.

#include <gtest/gtest.h>

#include <csignal>
#include <cstddef>
#include <cstring>
#include <functional>
#include <string>

#include "project/crash_record.h"

namespace {

using vermilion::CrashRecord;

// A record as the handler writes it: SIGSEGV at address 0x10, three frames.
CrashRecord good_record() {
    CrashRecord record{};
    std::memcpy(record.magic, vermilion::kCrashMagic, sizeof record.magic);
    record.version = vermilion::kCrashVersion;
    record.signal = SIGSEGV;
    record.code = SEGV_MAPERR;
    record.fault_address = 0x10;
    record.frame_count = 3;
    record.frames[0] = 0x1111;
    record.frames[1] = 0x2222;
    record.frames[2] = 0x3333;
    return record;
}

std::string bytes_of(const CrashRecord& record) {
    return std::string(reinterpret_cast<const char*>(&record), sizeof record);
}

TEST(CrashRecord, TakesAWholeRecord) {
    const auto parsed = vermilion::parse_crash_record(bytes_of(good_record()));
    ASSERT_TRUE(parsed) << parsed.error().message;
    const CrashRecord& record = parsed.value();
    EXPECT_EQ(record.signal, SIGSEGV);
    EXPECT_EQ(record.code, SEGV_MAPERR);
    EXPECT_EQ(record.fault_address, 0x10u);
    EXPECT_EQ(record.frame_count, 3u);
    EXPECT_EQ(record.frames[2], 0x3333u);
}

TEST(CrashRecord, TakesEverySignalTheHandlerCatchesAndBothEndsOfTheFrameCount) {
    for (const int signal : vermilion::kCrashSignals) {
        for (const std::uint32_t count : {0u, 1u, 64u}) {
            CrashRecord record = good_record();
            record.signal = signal;
            record.frame_count = count;
            EXPECT_TRUE(vermilion::parse_crash_record(bytes_of(record)))
                << "signal " << signal << ", " << count << " frames";
        }
    }
}

TEST(CrashRecord, RefusesEachFault) {
    struct Case {
        const char* what;
        std::function<void(CrashRecord&)> change;
        const char* reason;
    };
    const Case cases[] = {
        {"a wrong mark", [](CrashRecord& r) { r.magic[0] = 'X'; }, "the crash record's mark"},
        {"no NUL after the mark", [](CrashRecord& r) { r.magic[7] = '!'; },
         "the crash record's mark"},
        {"version 0", [](CrashRecord& r) { r.version = 0; }, "its version is 0, not 1"},
        {"version 2", [](CrashRecord& r) { r.version = 2; }, "its version is 2, not 1"},
        {"65 frames", [](CrashRecord& r) { r.frame_count = 65; }, "it holds 65 frames"},
        {"a huge count", [](CrashRecord& r) { r.frame_count = 0xffffffffu; }, "frames, not 0"},
        {"SIGKILL", [](CrashRecord& r) { r.signal = SIGKILL; }, "is not one the handler catches"},
        {"SIGTERM", [](CrashRecord& r) { r.signal = SIGTERM; }, "is not one the handler catches"},
        {"signal 0", [](CrashRecord& r) { r.signal = 0; }, "its signal 0 is not one"},
        {"a negative signal", [](CrashRecord& r) { r.signal = -11; }, "its signal -11"},
    };
    for (const Case& c : cases) {
        CrashRecord record = good_record();
        c.change(record);
        const auto parsed = vermilion::parse_crash_record(bytes_of(record));
        ASSERT_FALSE(parsed) << c.what;
        EXPECT_EQ(parsed.error().message.rfind("Refused a crash record: ", 0), 0u) << c.what;
        EXPECT_NE(parsed.error().message.find(c.reason), std::string::npos)
            << c.what << ": " << parsed.error().message;
    }
}

TEST(CrashRecord, RefusesAnythingButOneRecordsSize) {
    const std::string whole = bytes_of(good_record());
    for (const std::size_t size :
         {std::size_t{0}, std::size_t{8}, whole.size() - 1, whole.size() + 1, whole.size() * 2}) {
        std::string bytes = whole + whole;
        bytes.resize(size);
        const auto parsed = vermilion::parse_crash_record(bytes);
        ASSERT_FALSE(parsed) << size;
        EXPECT_EQ(parsed.error().message, "Refused a crash record: it is " + std::to_string(size) +
                                              " bytes, not " + std::to_string(whole.size()));
    }
}

TEST(CrashRecord, OneRecordFitsInOneAtomicPipeWrite) {
    EXPECT_EQ(sizeof(CrashRecord), 544u);
    EXPECT_LE(sizeof(CrashRecord), static_cast<std::size_t>(PIPE_BUF));
    EXPECT_EQ(offsetof(CrashRecord, fault_address), 24u);
    EXPECT_EQ(offsetof(CrashRecord, frames), 32u);
}

} // namespace
