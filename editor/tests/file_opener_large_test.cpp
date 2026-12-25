// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of FileOpener's questions on a real main loop and real files (no window and no display):
// the large-file question before the check (LB-7), and the binary and long-line ones after it.

#include <glib.h>
#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "core/open_messages.h"
#include "core/text_scan.h"
#include "ui/file_opener.h"

namespace {

namespace fs = std::filesystem;
using vermilion::OpenQuestion;
using vermilion::OpenWarning;
using vermilion::ScanResult;
using vermilion::ui::FileOpener;

constexpr std::size_t kMegabyte = 1048576;

// Runs the main loop until `done` is true, for at most ten seconds.
bool pump_until(const std::function<bool()>& done) {
    const gint64 deadline = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < deadline) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

// Runs the main loop for `ms` milliseconds.
void pump_for(int ms) {
    const gint64 end = g_get_monotonic_time() + ms * 1000;
    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

// One question the opener put: its texts and buttons, and how to answer it.
struct Asked {
    std::string message;
    std::string detail;
    std::vector<std::string> buttons;
    std::function<void(int)> answer;
};

class FileOpenerQuestionTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::unique_ptr<gchar, decltype(&g_free)> folder(
            g_dir_make_tmp("vermilion-opener-large-XXXXXX", nullptr), &g_free);
        ASSERT_NE(folder, nullptr);
        root_ = folder.get();
        opener_ = std::make_unique<FileOpener>(
            nullptr, FileOpener::Callbacks{
                         [this](const std::string& message) { messages_.push_back(message); },
                         [this](const std::string&, const std::string&) { ++errors_; },
                         [](const std::string&) { return false; },
                         [this](const std::string&, const std::string& title, const ScanResult&,
                                bool) { opened_.push_back(title); },
                         [this] { ++idle_; }});
        opener_->set_asker([this](const std::string& message, const std::string& detail,
                                  const std::vector<std::string>& buttons,
                                  std::function<void(int)> answer) {
            if (answer_at_once_ >= 0) {
                asked_.push_back({message, detail, buttons, nullptr});
                answer(answer_at_once_);
                return;
            }
            asked_.push_back({message, detail, buttons, std::move(answer)});
        });
    }

    void TearDown() override {
        opener_.reset();
        std::error_code error;
        fs::remove_all(root_, error);
    }

    // Writes `bytes` bytes of plain text, in lines of 21 bytes (the last one may be cut short),
    // and returns the file's path.
    std::string write_text(const std::string& name, std::size_t bytes) {
        const std::string path = (fs::path(root_) / name).string();
        const std::string line = "a line of plain text\n";
        std::string text;
        while (text.size() < bytes) {
            text += line;
        }
        text.resize(bytes);
        std::ofstream(path, std::ios::binary) << text;
        return path;
    }

    // Writes `bytes` bytes holding NUL characters (a binary file) and returns its path.
    std::string write_binary(const std::string& name, std::size_t bytes) {
        const std::string path = (fs::path(root_) / name).string();
        std::string data(bytes, 'x');
        for (std::size_t at = 0; at < bytes; at += 4096) {
            data[at] = '\0';
        }
        std::ofstream(path, std::ios::binary) << data;
        return path;
    }

    // True when no status line so far is a progress line of a check ("Checking ...").
    bool nothing_checked() const {
        for (const std::string& message : messages_) {
            if (message.rfind("Checking ", 0) == 0) {
                return false;
            }
        }
        return opener_->check_us() == 0;
    }

    std::string root_;
    std::unique_ptr<FileOpener> opener_;
    std::vector<std::string> messages_;
    std::vector<std::string> opened_;
    std::vector<Asked> asked_;
    int answer_at_once_ = -1; // 0 or 1: the asker answers before it returns
    int errors_ = 0;
    int idle_ = 0;
};

TEST_F(FileOpenerQuestionTest, AFileOverTheLimitIsAskedAboutBeforeItsCheck) {
    opener_->set_large_file_limit(1);
    const std::string path = write_text("big.txt", kMegabyte + 100);
    opener_->open_path(path);
    ASSERT_TRUE(pump_until([this] { return asked_.size() == 1; }));
    const OpenQuestion expected = vermilion::large_file_question("big.txt", kMegabyte + 100);
    EXPECT_EQ(asked_[0].message, expected.message);
    EXPECT_EQ(asked_[0].detail, expected.detail);
    EXPECT_EQ(asked_[0].buttons, (std::vector<std::string>{"Open Anyway", "Cancel"}));
    ASSERT_FALSE(messages_.empty());
    EXPECT_EQ(messages_.back(), expected.message);
    pump_for(300);
    EXPECT_TRUE(nothing_checked());
    EXPECT_TRUE(opened_.empty());
    EXPECT_EQ(idle_, 0);
}

TEST_F(FileOpenerQuestionTest, CancelOpensNothingAndChecksNothing) {
    opener_->set_large_file_limit(1);
    opener_->open_path(write_text("big.txt", kMegabyte + 100));
    ASSERT_TRUE(pump_until([this] { return asked_.size() == 1; }));
    asked_[0].answer(1);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_TRUE(opened_.empty());
    EXPECT_TRUE(nothing_checked());
    EXPECT_EQ(errors_, 0);
    EXPECT_EQ(asked_.size(), std::size_t{1});
}

TEST_F(FileOpenerQuestionTest, OpenAnywayChecksTheFileAndOpensIt) {
    opener_->set_large_file_limit(1);
    opener_->open_path(write_text("big.txt", kMegabyte + 100));
    ASSERT_TRUE(pump_until([this] { return asked_.size() == 1; }));
    asked_[0].answer(0);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(opened_, std::vector<std::string>{"big.txt"});
    EXPECT_GT(opener_->check_us(), 0);
    EXPECT_EQ(asked_.size(), std::size_t{1});
}

TEST_F(FileOpenerQuestionTest, AFileOfExactlyTheLimitOpensWithoutAQuestion) {
    opener_->set_large_file_limit(1);
    opener_->open_path(write_text("exact.txt", kMegabyte));
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_TRUE(asked_.empty());
    EXPECT_EQ(opened_, std::vector<std::string>{"exact.txt"});
}

TEST_F(FileOpenerQuestionTest, TheLimitSetLastIsTheOneUsed) {
    const std::string path = write_text("mid.txt", 3 * kMegabyte / 2);
    opener_->set_large_file_limit(2);
    opener_->open_path(path);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_TRUE(asked_.empty());
    opener_->set_large_file_limit(1);
    opener_->open_path(path);
    ASSERT_TRUE(pump_until([this] { return asked_.size() == 1; }));
    EXPECT_EQ(asked_[0].message,
              vermilion::large_file_question("mid.txt", 3 * kMegabyte / 2).message);
}

TEST_F(FileOpenerQuestionTest, TheDefaultLimitLetsSmallFilesThrough) {
    opener_->open_path(write_text("small.txt", 64 * 1024));
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_TRUE(asked_.empty());
    EXPECT_EQ(opened_, std::vector<std::string>{"small.txt"});
}

TEST_F(FileOpenerQuestionTest, ALargeBinaryFileIsAskedAboutTwice) {
    opener_->set_large_file_limit(1);
    opener_->open_path(write_binary("big.bin", kMegabyte + 100));
    ASSERT_TRUE(pump_until([this] { return asked_.size() == 1; }));
    EXPECT_EQ(asked_[0].message,
              vermilion::large_file_question("big.bin", kMegabyte + 100).message);
    asked_[0].answer(0);
    ASSERT_TRUE(pump_until([this] { return asked_.size() == 2; }));
    EXPECT_EQ(asked_[1].message,
              vermilion::open_question("big.bin", OpenWarning::Binary, 0).message);
    EXPECT_EQ(asked_[1].buttons, (std::vector<std::string>{"Open Anyway", "Cancel"}));
    EXPECT_TRUE(opened_.empty());
    asked_[1].answer(0);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(opened_, std::vector<std::string>{"big.bin"});
}

TEST_F(FileOpenerQuestionTest, ALongLineIsStillAskedAboutAfterTheCheck) {
    opener_->set_long_line_limit(1000);
    const std::string path = (fs::path(root_) / "long.txt").string();
    std::ofstream(path, std::ios::binary) << std::string(5000, 'a') << '\n';
    opener_->open_path(path);
    ASSERT_TRUE(pump_until([this] { return asked_.size() == 1; }));
    EXPECT_EQ(asked_[0].message,
              vermilion::open_question("long.txt", OpenWarning::LongLine, 5000).message);
    EXPECT_GT(opener_->check_us(), 0);
    asked_[0].answer(1);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_TRUE(opened_.empty());
}

TEST_F(FileOpenerQuestionTest, TheNextFileWaitsForTheAnswer) {
    opener_->set_large_file_limit(1);
    const std::string big = write_text("big.txt", kMegabyte + 100);
    const std::string small = write_text("small.txt", 100);
    opener_->open_paths({big, small});
    ASSERT_TRUE(pump_until([this] { return asked_.size() == 1; }));
    pump_for(300);
    EXPECT_TRUE(opened_.empty());
    asked_[0].answer(1);
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(opened_, std::vector<std::string>{"small.txt"});
}

TEST_F(FileOpenerQuestionTest, AnAnswerGivenAtOnceWorksForBothButtons) {
    opener_->set_large_file_limit(1);
    const std::string first = write_text("first.txt", kMegabyte + 100);
    const std::string second = write_text("second.txt", kMegabyte + 100);
    const std::string third = write_text("third.txt", 100);
    answer_at_once_ = 1;
    opener_->open_paths({first, third});
    ASSERT_TRUE(pump_until([this] { return idle_ == 1; }));
    EXPECT_EQ(opened_, std::vector<std::string>{"third.txt"});
    answer_at_once_ = 0;
    opener_->open_path(second);
    ASSERT_TRUE(pump_until([this] { return idle_ == 2; }));
    EXPECT_EQ(opened_, (std::vector<std::string>{"third.txt", "second.txt"}));
    EXPECT_EQ(asked_.size(), std::size_t{2});
}

} // namespace
