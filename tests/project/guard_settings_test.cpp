// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the lock time read from settings.ini, and of the guard's fixed times.

#include "project/guard_settings.h"

#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <climits>
#include <string>
#include <vector>

#include "core/settings_file.h"
#include "project_test_util.h"

namespace {

using vermilion::kDefaultLockMinutes;
using vermilion::read_lock_minutes;

class LockMinutesTest : public project_test::FolderTest {
protected:
    std::string path() const { return at("settings.ini"); }
};

TEST_F(LockMinutesTest, ReadsTheSettingOrGivesTheDefault) {
    struct Case {
        const char* name;
        std::string text;
        int minutes;
    };
    const std::string key = "[encrypted]\nlock_minutes=";
    const Case cases[] = {
        {"twelve", key + "12\n", 12},
        {"the fewest", key + "1\n", 1},
        {"the most", key + "60\n", 60},
        {"beside other settings", "[editor]\ntab_width=8\n" + key + "7\n# note\n", 7},
        {"zero", key + "0\n", kDefaultLockMinutes},
        {"one past the most", key + "61\n", kDefaultLockMinutes},
        {"negative", key + "-3\n", kDefaultLockMinutes},
        {"past an int", key + "99999999999\n", kDefaultLockMinutes},
        {"a word", key + "never\n", kDefaultLockMinutes},
        {"nothing", key + "\n", kDefaultLockMinutes},
        {"a fraction", key + "1.5\n", kDefaultLockMinutes},
        {"hexadecimal", key + "0x10\n", kDefaultLockMinutes},
        {"a number then a word", key + "12 minutes\n", 12},
        {"another group", "[editor]\nlock_minutes=12\n", kDefaultLockMinutes},
        {"another key", "[encrypted]\nlock_seconds=12\n", kDefaultLockMinutes},
        {"not a key file", "lock_minutes=12\n", kDefaultLockMinutes},
        {"an empty file", "", kDefaultLockMinutes},
    };
    for (const Case& one : cases) {
        SCOPED_TRACE(one.name);
        make_file("settings.ini", one.text);
        EXPECT_EQ(read_lock_minutes(path()), one.minutes);
        // It writes nothing: the file is as it was and nothing is beside it.
        EXPECT_EQ(text_of("settings.ini"), one.text);
        EXPECT_EQ(names_in(""), std::vector<std::string>{"settings.ini"});
    }
}

TEST_F(LockMinutesTest, NoFileGivesTheDefault) {
    EXPECT_EQ(read_lock_minutes(path()), kDefaultLockMinutes);
    EXPECT_EQ(read_lock_minutes(at("missing/vermilion/settings.ini")), kDefaultLockMinutes);
    EXPECT_TRUE(names_in("").empty());
}

TEST_F(LockMinutesTest, AFileLargerThanTheSettingsLimitGivesTheDefault) {
    const std::string setting = "[encrypted]\nlock_minutes=12\n";
    std::string text = setting + std::string(vermilion::kSettingsFileLimit - setting.size(), '#');
    make_file("settings.ini", text);
    EXPECT_EQ(read_lock_minutes(path()), 12);
    make_file("settings.ini", text + "#");
    EXPECT_EQ(read_lock_minutes(path()), kDefaultLockMinutes);
}

TEST_F(LockMinutesTest, AFolderOrAFifoIsNeverRead) {
    make_folder("settings.ini");
    EXPECT_EQ(read_lock_minutes(path()), kDefaultLockMinutes);
    ASSERT_EQ(::mkfifo(at("fifo").c_str(), 0600), 0);
    EXPECT_EQ(read_lock_minutes(at("fifo")), kDefaultLockMinutes); // returns: it never waits
}

TEST_F(LockMinutesTest, AFileItCannotReadGivesTheDefault) {
    if (::geteuid() == 0) {
        GTEST_SKIP() << "root may read every file";
    }
    make_file("settings.ini", "[encrypted]\nlock_minutes=12\n");
    ASSERT_EQ(::chmod(path().c_str(), 0), 0);
    EXPECT_EQ(read_lock_minutes(path()), kDefaultLockMinutes);
}

TEST(LockMinutes, OnlyOneToSixtyAreUsable) {
    struct Case {
        int given;
        int usable;
    };
    const Case cases[] = {{INT_MIN, 5}, {-1, 5},  {0, 5},  {1, 1},      {2, 2},
                          {59, 59},     {60, 60}, {61, 5}, {INT_MAX, 5}};
    for (const Case& one : cases) {
        EXPECT_EQ(vermilion::usable_lock_minutes(one.given), one.usable) << one.given;
    }
}

TEST(GuardTimes, AreTheFixedValues) {
    EXPECT_STREQ(vermilion::kLockMinutesGroup, "encrypted");
    EXPECT_STREQ(vermilion::kLockMinutesKey, "lock_minutes");
    EXPECT_EQ(kDefaultLockMinutes, 5);
    EXPECT_EQ(vermilion::kFewestLockMinutes, 1);
    EXPECT_EQ(vermilion::kMostLockMinutes, 60);
    EXPECT_EQ(vermilion::kCountdownMs, 30000);
    EXPECT_EQ(vermilion::kWorkLimitMs, 43200000);
    EXPECT_EQ(vermilion::kAnswerDeadlineMs, 5000);
    EXPECT_EQ(vermilion::kSleepAnswerDeadlineMs, 1500);
    EXPECT_EQ(vermilion::kScreenLockConfirmMs, 5000);
    EXPECT_EQ(vermilion::kEndGraceMs, 3000);
    EXPECT_EQ(vermilion::kSleepEndGraceMs, 1000);
    EXPECT_EQ(vermilion::kLoginCheckGraceMs, 10000);
    EXPECT_EQ(vermilion::kGuardGoneMs, 10000);
}

} // namespace
