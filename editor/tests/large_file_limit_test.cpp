// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the large-file limit (bug LB-7): its setting, the size check and the question's text.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <string>

#include "core/editor_settings.h"
#include "core/open_messages.h"
#include "core/settings_file.h"
#include "core/settings_keys.h"
#include "core/text_scan.h"
#include "settings_test_dir.h"

namespace {

using settings_test::SettingsDir;
using vermilion::default_settings;
using vermilion::EditorSettings;
using vermilion::load_settings;
using vermilion::normalise_settings;
using vermilion::OpenQuestion;
using vermilion::over_large_file_limit;
using vermilion::SettingsFile;
using vermilion::store_settings;

constexpr std::uint64_t kMegabyte = 1048576;

class LargeFileLimitFileTest : public SettingsDir {
protected:
    // Reads the settings file from disk with a fresh SettingsFile.
    EditorSettings read_back() const {
        SettingsFile reader(path_);
        reader.load();
        return load_settings(reader);
    }

    // Stores `settings` over the file as it is on disk now, and saves it.
    void store(const EditorSettings& settings) const {
        SettingsFile file(path_);
        file.load();
        store_settings(settings, file);
        ASSERT_TRUE(file.save().is_ok());
    }
};

TEST(LargeFileLimit, TheApprovedNameAndBounds) {
    namespace names = vermilion::settings;
    EXPECT_EQ(std::string(names::kLargeFileLimit), std::string("large_file_limit"));
    EXPECT_EQ(names::kLargeFileLimitDefault, 100);
    EXPECT_EQ(names::kLargeFileLimitMin, 10);
    EXPECT_EQ(names::kLargeFileLimitMax, 10000);
    EXPECT_EQ(default_settings().large_file_limit, std::uint64_t{100});
}

TEST(LargeFileLimit, TheLimitTakesPartInEquality) {
    EditorSettings other = default_settings();
    other.large_file_limit = 200;
    EXPECT_FALSE(other == default_settings());
    EXPECT_TRUE(other != default_settings());
}

TEST(LargeFileLimit, NormalisingKeepsTheLimitBetweenItsBounds) {
    EditorSettings settings = default_settings();
    settings.large_file_limit = 0;
    EXPECT_EQ(normalise_settings(settings).large_file_limit, std::uint64_t{10});
    settings.large_file_limit = 10;
    EXPECT_EQ(normalise_settings(settings).large_file_limit, std::uint64_t{10});
    settings.large_file_limit = 10000;
    EXPECT_EQ(normalise_settings(settings).large_file_limit, std::uint64_t{10000});
    settings.large_file_limit = 10001;
    const EditorSettings once = normalise_settings(settings);
    EXPECT_EQ(once.large_file_limit, std::uint64_t{10000});
    EXPECT_TRUE(normalise_settings(once) == once);
}

TEST_F(LargeFileLimitFileTest, TheKeyIsReadFromTheFilesGroup) {
    put("[files]\nlarge_file_limit=250\n");
    EXPECT_EQ(read_back().large_file_limit, std::uint64_t{250});
}

TEST_F(LargeFileLimitFileTest, ValuesOutsideTheBoundsAreMovedToTheNearest) {
    put("[files]\nlarge_file_limit=5\n");
    EXPECT_EQ(read_back().large_file_limit, std::uint64_t{10});
    put("[files]\nlarge_file_limit=20000\n");
    EXPECT_EQ(read_back().large_file_limit, std::uint64_t{10000});
    put("[files]\nlarge_file_limit=-3\n");
    EXPECT_EQ(read_back().large_file_limit, std::uint64_t{10});
}

TEST_F(LargeFileLimitFileTest, TextThatIsNotAValueGivesTheDefault) {
    put("[files]\nlarge_file_limit=abc\n");
    EXPECT_EQ(read_back().large_file_limit, std::uint64_t{100});
    put("[files]\nlarge_file_limit=99999999999\n");
    EXPECT_EQ(read_back().large_file_limit, std::uint64_t{100});
    put("[editor]\nlarge_file_limit=500\n");
    EXPECT_EQ(read_back().large_file_limit, std::uint64_t{100});
}

TEST_F(LargeFileLimitFileTest, AChangedLimitIsWrittenAndReadBack) {
    EditorSettings settings = default_settings();
    settings.large_file_limit = 500;
    store(settings);
    EXPECT_NE(text().find("[files]\nlarge_file_limit=500\n"), std::string::npos);
    EXPECT_EQ(read_back().large_file_limit, std::uint64_t{500});
}

TEST_F(LargeFileLimitFileTest, TheDefaultIsNotWrittenAndOtherKeysStay) {
    put("[files]\nlong_line_limit=20000\n");
    EditorSettings settings = read_back();
    store(settings);
    EXPECT_EQ(text().find("large_file_limit"), std::string::npos);
    settings.large_file_limit = 30;
    store(settings);
    const EditorSettings back = read_back();
    EXPECT_EQ(back.large_file_limit, std::uint64_t{30});
    EXPECT_EQ(back.long_line_limit, std::uint64_t{20000});
}

TEST_F(LargeFileLimitFileTest, AnOutOfBoundsValueIsStoredNormalised) {
    EditorSettings settings = default_settings();
    settings.large_file_limit = 3;
    store(settings);
    EXPECT_NE(text().find("large_file_limit=10\n"), std::string::npos);
}

TEST(LargeFileLimit, TheSizeIsComparedInTheProgramsMegabytes) {
    EXPECT_FALSE(over_large_file_limit(0, 100));
    EXPECT_FALSE(over_large_file_limit(100 * kMegabyte - 1, 100));
    EXPECT_FALSE(over_large_file_limit(100 * kMegabyte, 100));
    EXPECT_TRUE(over_large_file_limit(100 * kMegabyte + 1, 100));
    EXPECT_FALSE(over_large_file_limit(10 * kMegabyte, 10));
    EXPECT_TRUE(over_large_file_limit(10 * kMegabyte + 1, 10));
    EXPECT_FALSE(over_large_file_limit(104857600, 100));
    EXPECT_TRUE(over_large_file_limit(104857601, 100));
    EXPECT_FALSE(over_large_file_limit(100000001, 100));
}

TEST(LargeFileLimit, AZeroLimitAsksForEveryByte) {
    EXPECT_FALSE(over_large_file_limit(0, 0));
    EXPECT_TRUE(over_large_file_limit(1, 0));
}

TEST(LargeFileLimit, ALimitTooLargeToCountInBytesIsNeverExceeded) {
    const std::uint64_t most = std::numeric_limits<std::uint64_t>::max();
    const std::uint64_t highest = most / kMegabyte;
    EXPECT_FALSE(over_large_file_limit(most, highest + 1));
    EXPECT_FALSE(over_large_file_limit(most, most));
    EXPECT_FALSE(over_large_file_limit(highest * kMegabyte, highest));
    EXPECT_TRUE(over_large_file_limit(highest * kMegabyte + 1, highest));
}

TEST(LargeFileLimit, TheQuestionGivesTheSizeWithOneDecimal) {
    const OpenQuestion question = vermilion::large_file_question("big.log", 412345678);
    EXPECT_EQ(question.message, std::string("\u201c"
                                            "big.log"
                                            "\u201d is 393.2 MB."));
    EXPECT_EQ(question.detail, std::string("Files this large can use several times their size in "
                                           "memory and make the editor slow."));
}

TEST(LargeFileLimit, TheQuestionUsesTheReloadQuestionsMegabytes) {
    EXPECT_EQ(vermilion::large_file_question("a", 100 * kMegabyte + 1).message,
              std::string("\u201c"
                          "a"
                          "\u201d is 100.0 MB."));
    EXPECT_EQ(vermilion::large_file_question("a", 2500 * kMegabyte).message,
              std::string("\u201c"
                          "a"
                          "\u201d is 2500.0 MB."));
    EXPECT_EQ(vermilion::large_file_question("a", 1572864).message,
              std::string("\u201c"
                          "a"
                          "\u201d is 1.5 MB."));
}

} // namespace
