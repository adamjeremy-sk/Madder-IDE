// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the crash note: its name from the local time, its text with frames named from a name
// map, placed in a file or bare, and its writing into the project's .vermilion/crash folder
// without following a link, the ten newest kept.

#include "apps/vermilion-guard/crash_note.h"

#include <glib.h>
#include <gtest/gtest.h>

#include <csignal>
#include <string>
#include <vector>

#include "trace_fixture.h"

namespace {

using vermilion::CrashNote;

std::string local(std::int64_t seconds, const char* format) {
    g_autoptr(GDateTime) time = g_date_time_new_from_unix_local(seconds);
    g_autofree char* text = g_date_time_format(time, format);
    return text;
}

CrashNote sample_note() {
    CrashNote note;
    note.version = "0.9.0";
    note.started_us = 1766200000LL * G_USEC_PER_SEC;
    note.ended_us = note.started_us + 3723LL * G_USEC_PER_SEC + 500;
    note.record.signal = SIGSEGV;
    note.record.frame_count = 4;
    note.record.frames[0] = 0x55550000101cULL; // in the program, inside a named function
    note.record.frames[1] = 0x555500002000ULL; // in the program, between functions
    note.record.frames[2] = 0x7f0000001235ULL; // in a library
    note.record.frames[3] = 0x10ULL;           // in no map
    note.maps = vermilion::parse_process_maps(
                    "555500000000-555500001000 r--p 00000000 08:01 11 /opt/v/vermilion-ide\n"
                    "555500001000-555500003000 r-xp 00001000 08:01 11 /opt/v/vermilion-ide\n"
                    "7f0000000000-7f0000002000 r-xp 00000000 08:01 12 /usr/lib/libz.so.1\n")
                    .value();
    note.program = "/opt/v/vermilion-ide";
    note.names = std::make_shared<vermilion::NameMap>(
        vermilion::parse_name_map("vermilion-names 1 abcd\n"
                                  "0000000000001000 0000000000000100 vermilion::crash_here(int)\n")
            .value());
    return note;
}

class CrashNoteTest : public guard_test::TraceTest {
protected:
    void SetUp() override {
        TraceTest::SetUp();
        make_folder("mount/.vermilion");
    }
};

TEST_F(CrashNoteTest, SaysWhatCrashedWhenAndWhere) {
    const CrashNote note = sample_note();
    const std::string expected = "Vermilion Editor crashed.\n"
                                 "Version: 0.9.0\n"
                                 "Time: " +
                                 local(note.ended_us / G_USEC_PER_SEC, "%Y-%m-%d %H:%M:%S %:z") +
                                 "\n" +
                                 "Ran for: 1 h 2 min 3 s\n"
                                 "Signal: SIGSEGV (11)\n"
                                 "Call stack, innermost first:\n"
                                 "#0 vermilion::crash_here(int) + 0x1c\n"
                                 "#1 /opt/v/vermilion-ide + 0x2000\n"
                                 "#2 /usr/lib/libz.so.1 + 0x1235\n"
                                 "#3 0x0000000000000010\n";
    EXPECT_EQ(vermilion::crash_note_text(note), expected);
}

TEST_F(CrashNoteTest, NamesNoFunctionWithoutItsMapAndNoDurationWithoutItsStart) {
    CrashNote note = sample_note();
    note.names = nullptr;
    note.started_us = 0;
    note.record.signal = SIGABRT;
    note.record.frame_count = 1;
    const std::string text = vermilion::crash_note_text(note);
    EXPECT_NE(text.find("Ran for: unknown\n"), std::string::npos);
    EXPECT_NE(text.find("Signal: SIGABRT (6)\n"), std::string::npos);
    EXPECT_NE(text.find("#0 /opt/v/vermilion-ide + 0x101c\n"), std::string::npos);
    note = sample_note();
    note.program = "/opt/other/vermilion-ide"; // the map is of another program
    EXPECT_NE(vermilion::crash_note_text(note).find("#0 /opt/v/vermilion-ide + 0x101c\n"),
              std::string::npos);
}

TEST_F(CrashNoteTest, IsNamedByTheLocalTimeOfTheCrash) {
    const std::int64_t when = 1766200000LL * G_USEC_PER_SEC;
    const std::string name = vermilion::crash_note_name(when);
    EXPECT_EQ(name, local(1766200000LL, "%Y-%m-%d_%H-%M-%S") + ".txt");
    EXPECT_TRUE(vermilion::is_crash_note_name(name));
    for (const char* other : {"2026-12-20_08-15-02.txt.", "2026-12-20 08-15-02.txt", "x.txt",
                              "2026-12-20_08-15-0a.txt", ".2026-12-20_08-15-02.tx", ""}) {
        EXPECT_FALSE(vermilion::is_crash_note_name(other)) << other;
    }
}

TEST_F(CrashNoteTest, WritesItPrivatelyAndKeepsTheTenNewest) {
    for (int i = 0; i < 12; ++i) {
        const std::string name =
            "2026-12-20_08-15-" + std::string(i < 10 ? "0" : "") + std::to_string(i) + ".txt";
        ASSERT_TRUE(vermilion::write_crash_note(at("mount"), name, "note " + std::to_string(i)));
        if (i == 0) {
            EXPECT_EQ(mode_of("mount/.vermilion/crash"), 0700u);
            make_file("mount/.vermilion/crash/keep.me", "not a note");
        }
    }
    EXPECT_EQ(mode_of("mount/.vermilion/crash/2026-12-20_08-15-11.txt"), 0600u);
    EXPECT_EQ(bytes_of("mount/.vermilion/crash/2026-12-20_08-15-11.txt"), "note 11");
    EXPECT_FALSE(exists("mount/.vermilion/crash/2026-12-20_08-15-00.txt"));
    EXPECT_FALSE(exists("mount/.vermilion/crash/2026-12-20_08-15-01.txt"));
    EXPECT_TRUE(exists("mount/.vermilion/crash/2026-12-20_08-15-02.txt"));
    EXPECT_TRUE(exists("mount/.vermilion/crash/keep.me"));
}

// Ten notes named later than now (a clock once wrong, another time zone, the repeated hour when
// summer time ends): the note just written is still kept, with the nine newest others (R1f-12).
TEST_F(CrashNoteTest, NeverDeletesTheNoteJustWritten) {
    for (int i = 0; i < 10; ++i) {
        ASSERT_TRUE(vermilion::write_crash_note(
            at("mount"), "2030-01-01_00-00-0" + std::to_string(i) + ".txt", "later"));
    }
    ASSERT_TRUE(vermilion::write_crash_note(at("mount"), "2026-12-20_08-15-00.txt", "now"));
    EXPECT_EQ(bytes_of("mount/.vermilion/crash/2026-12-20_08-15-00.txt"), "now");
    EXPECT_FALSE(exists("mount/.vermilion/crash/2030-01-01_00-00-00.txt"));
    EXPECT_TRUE(exists("mount/.vermilion/crash/2030-01-01_00-00-01.txt"));
}

TEST_F(CrashNoteTest, NeverFollowsALink) {
    make_file("outside/target.txt", "theirs");
    make_link("mount/.vermilion/crash/2026-12-20_08-15-00.txt", at("outside/target.txt"));
    ASSERT_TRUE(vermilion::write_crash_note(at("mount"), "2026-12-20_08-15-00.txt", "note"));
    EXPECT_EQ(bytes_of("outside/target.txt"), "theirs");
    EXPECT_EQ(bytes_of("mount/.vermilion/crash/2026-12-20_08-15-00.txt"), "note");
    for (const char* link : {"linked/.vermilion/crash", "other/.vermilion"}) {
        make_folder("outside/folder");
        make_folder(std::string(link).substr(0, std::string(link).rfind('/')));
        make_link(link, at("outside/folder"));
    }
    const std::string mount_of[] = {at("linked"), at("other")};
    for (const std::string& mount : mount_of) {
        const auto written = vermilion::write_crash_note(mount, "2026-12-20_08-15-00.txt", "note");
        ASSERT_FALSE(written);
        EXPECT_NE(written.error().message.find(vermilion::kCrashNoteLinkReason), std::string::npos);
    }
    EXPECT_FALSE(exists("outside/folder/2026-12-20_08-15-00.txt"));
    EXPECT_FALSE(exists("outside/folder/crash"));
    const auto unmade = vermilion::write_crash_note(at("nothing"), "2026-12-20_08-15-00.txt", "n");
    ASSERT_FALSE(unmade);
    EXPECT_EQ(unmade.error().message.rfind("Could not write " + at("nothing"), 0), 0u);
    EXPECT_FALSE(exists("nothing"));
}

} // namespace
