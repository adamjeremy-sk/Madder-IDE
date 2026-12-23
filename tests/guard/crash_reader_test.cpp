// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the guard's end of a crash pipe (whole records, the last one kept) and of a process's
// end seen through its pidfd, on pipes and children of the test.

#include <fcntl.h>
#include <gtest/gtest.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <climits>
#include <csignal>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "apps/vermilion-guard/crash_reader.h"
#include "apps/vermilion-guard/pid_watch.h"
#include "test_loop.h"

namespace guard_test {
namespace {

using vermilion::CrashBytes;
using vermilion::CrashRecord;
using vermilion::kCrashMagic;

// The bytes of a record of `signal` with `frames` frames, each frame its index plus one.
std::string record_bytes(int signal, std::uint32_t frames) {
    CrashRecord record{};
    std::memcpy(record.magic, vermilion::kCrashMagic, sizeof record.magic);
    record.version = vermilion::kCrashVersion;
    record.signal = signal;
    record.frame_count = frames;
    for (std::uint32_t i = 0; i < frames; ++i) {
        record.frames[i] = i + 1;
    }
    return std::string(reinterpret_cast<const char*>(&record), sizeof record);
}

TEST(CrashBytesTest, KeepsTheLastWholeRecord) {
    const std::string first = record_bytes(SIGSEGV, 3);
    const std::string second = record_bytes(SIGABRT, 5);
    CrashBytes bytes;
    EXPECT_FALSE(bytes.last().has_value());
    bytes.add(first.substr(0, 100)); // a record comes whole, but it may be read in parts
    EXPECT_FALSE(bytes.last().has_value());
    bytes.add(first.substr(100) + second.substr(0, 7));
    ASSERT_TRUE(bytes.last().has_value());
    EXPECT_EQ(bytes.last()->signal, SIGSEGV);
    bytes.add(second.substr(7));
    ASSERT_TRUE(bytes.last().has_value());
    EXPECT_EQ(bytes.last()->signal, SIGABRT);
    EXPECT_EQ(bytes.last()->frame_count, 5u);
}

TEST(CrashBytesTest, FindsEachRecordByItsMarkWhateverCameBetween) {
    const std::string none = record_bytes(SIGSEGV, 0); // the handler's first record, no frames
    const std::string whole = record_bytes(SIGSEGV, 5);
    const std::string other = record_bytes(SIGBUS, 12);
    std::string refused = record_bytes(SIGBUS, 3);
    refused[8] = 7; // version 7
    struct Row {
        const char* what;
        std::vector<std::string> parts; // as they came, each read on its own
        int signal;                     // 0: no record
        std::uint32_t frames;
    };
    const Row rows[] = {
        {"nothing", {}, 0, 0},
        {"the first record alone", {none}, SIGSEGV, 0},
        {"the first, then the whole one", {none, whole}, SIGSEGV, 5},
        {"a stray byte before it", {"x" + whole}, SIGSEGV, 5},
        {"garbage before and after it", {std::string(700, '\x55'), whole, "garbage"}, SIGSEGV, 5},
        {"a short write, then a whole record", {other.substr(0, 100), whole}, SIGSEGV, 5},
        {"a whole record, then a short write", {whole, other.substr(0, 100)}, SIGSEGV, 5},
        {"a mark whose record is refused", {refused, whole}, SIGSEGV, 5},
        {"a record cut short at the end", {whole.substr(0, 543)}, 0, 0},
        {"only marks", {std::string(kCrashMagic, 8) + std::string(kCrashMagic, 8)}, 0, 0},
    };
    for (const Row& row : rows) {
        SCOPED_TRACE(row.what);
        std::string all;
        CrashBytes in_parts;
        for (const std::string& part : row.parts) {
            in_parts.add(part);
            all += part;
        }
        CrashBytes byte_by_byte;
        for (const char byte : all) {
            byte_by_byte.add(std::string_view(&byte, 1));
        }
        for (const CrashBytes* bytes : {&in_parts, &byte_by_byte}) {
            EXPECT_EQ(bytes->last().has_value(), row.signal != 0);
            if (row.signal != 0 && bytes->last()) {
                EXPECT_EQ(bytes->last()->signal, row.signal);
                EXPECT_EQ(bytes->last()->frame_count, row.frames);
                for (std::uint32_t i = 0; i < row.frames; ++i) {
                    EXPECT_EQ(bytes->last()->frames[i], i + 1); // none of another record's bytes
                }
            }
        }
    }
}

TEST(CrashReaderTest, ReadsWhatThePipeGaveBeforeItsWritersWent) {
    int ends[2] = {-1, -1};
    ASSERT_EQ(::pipe2(ends, O_CLOEXEC), 0);
    vermilion::CrashReader reader{vermilion::GuardFd(ends[0])};
    EXPECT_FALSE(reader.last_record().has_value());
    const std::string records = record_bytes(SIGBUS, 1) + record_bytes(SIGILL, 2);
    ASSERT_EQ(::write(ends[1], records.data(), records.size()),
              static_cast<ssize_t>(records.size()));
    iterate_for(20); // read in the main loop as it comes
    ::close(ends[1]);
    iterate_for(20);
    ASSERT_TRUE(reader.last_record().has_value());
    EXPECT_EQ(reader.last_record()->signal, SIGILL);
}

// A pipe full of marks (a program of the person's that writes without end, S3c-2): one turn of the
// main loop reads only some of it, and the last whole record behind it all is still found.
TEST(CrashReaderTest, AFullPipeIsReadInTurnsAndItsLastRecordStillFound) {
    int ends[2] = {-1, -1};
    ASSERT_EQ(::pipe2(ends, O_CLOEXEC | O_NONBLOCK), 0);
    const vermilion::GuardFd look(::fcntl(ends[0], F_DUPFD_CLOEXEC, 0));
    const vermilion::GuardFd write_end(ends[1]);
    const int size = ::fcntl(ends[1], F_SETPIPE_SZ, 512 * 1024);
    ASSERT_GE(size, 256 * 1024);
    std::string marks;
    while (marks.size() < 4096) {
        marks.append(vermilion::kCrashMagic, sizeof vermilion::kCrashMagic);
    }
    std::size_t written = 0;
    while (written < 192 * 1024) {
        ASSERT_EQ(::write(ends[1], marks.data(), marks.size()), static_cast<ssize_t>(marks.size()));
        written += marks.size();
    }
    const std::string record = record_bytes(SIGBUS, 3);
    ASSERT_EQ(::write(ends[1], record.data(), record.size()), static_cast<ssize_t>(record.size()));
    vermilion::CrashReader reader{vermilion::GuardFd(ends[0])};
    int left = 0;
    g_main_context_iteration(nullptr, FALSE);
    ASSERT_EQ(::ioctl(look.get(), FIONREAD, &left), 0);
    EXPECT_GT(left, 64 * 1024);
    EXPECT_LT(left, 192 * 1024);
    ASSERT_TRUE(reader.last_record().has_value()); // the IDE has ended: all that is there
    EXPECT_EQ(reader.last_record()->signal, SIGBUS);
}

// A writer that never stops, as the IDE ends: the last look reads no more than the pipe can hold.
TEST(CrashReaderTest, TheLastLookEndsWhileAProgramGoesOnWriting) {
    int ends[2] = {-1, -1};
    ASSERT_EQ(::pipe2(ends, O_CLOEXEC | O_NONBLOCK), 0);
    vermilion::CrashReader reader{vermilion::GuardFd(ends[0])};
    std::atomic<bool> stop{false};
    std::thread writer([&] {
        const std::string marks(4096, '\0');
        const gint64 end = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
        while (!stop && g_get_monotonic_time() < end) {
            (void)!::write(ends[1], marks.data(), marks.size());
        }
    });
    const gint64 start = g_get_monotonic_time();
    EXPECT_FALSE(reader.last_record().has_value());
    EXPECT_LT(g_get_monotonic_time() - start, 5 * G_USEC_PER_SEC);
    stop = true;
    writer.join();
    ::close(ends[1]);
}

TEST(PidWatchTest, TellsOnceWhenAChildOfTheTestEnds) {
    int ends[2] = {-1, -1};
    ASSERT_EQ(::pipe2(ends, O_CLOEXEC), 0);
    const pid_t child = ::fork();
    if (child == 0) {
        ::close(ends[1]);
        ::prctl(PR_SET_PDEATHSIG, SIGKILL);
        char byte = 0;
        while (::read(ends[0], &byte, 1) > 0) {
        }
        ::_exit(0);
    }
    ::close(ends[0]);
    int ended = 0;
    vermilion::PidWatch watch(child, [&ended] { ++ended; });
    EXPECT_GE(watch.pidfd(), 0);
    iterate_for(50);
    EXPECT_EQ(ended, 0);
    ::close(ends[1]); // it ends by itself
    EXPECT_TRUE(iterate_until([&ended] { return ended == 1; }, 5000));
    ::waitpid(child, nullptr, 0);
    iterate_for(20);
    EXPECT_EQ(ended, 1);
}

TEST(PidWatchTest, TellsSoonAfterwardsWhenThereIsNoSuchProcess) {
    int ended = 0;
    std::unique_ptr<vermilion::PidWatch> watch;
    watch = std::make_unique<vermilion::PidWatch>(INT_MAX, [&] {
        ++ended;
        watch.reset(); // destroyed inside its own callback
    });
    EXPECT_EQ(ended, 0); // never from inside the constructor
    EXPECT_EQ(watch->pidfd(), -1);
    EXPECT_TRUE(iterate_until([&ended] { return ended == 1; }, 5000));
    EXPECT_EQ(watch, nullptr);
}

} // namespace
} // namespace guard_test
