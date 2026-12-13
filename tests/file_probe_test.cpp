// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of FileProbe on a real main loop and real files (no window and no display): the scan, the
// bytes and the time it keeps (F1), the refusals of what is not a regular file (LB-3), the
// progress and the end of a probe.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "core/file_hash.h"
#include "core/text_scan.h"
#include "ui/file_probe.h"

namespace {

namespace fs = std::filesystem;
using vermilion::ScanResult;
using vermilion::TextScanner;
using vermilion::ui::FileProbe;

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
    const gint64 end = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

// Mixed text: lines of plain text with CR LF, LF and an accented letter, `lines` of them.
std::string sample_text(std::size_t lines) {
    std::string text;
    for (std::size_t i = 0; i < lines; ++i) {
        text += (i % 3 == 0) ? "caf\xC3\xA9 line\r\n" : "a line of plain text\n";
    }
    return text;
}

class FileProbeTest : public ::testing::Test {
protected:
    void SetUp() override {
        std::unique_ptr<gchar, decltype(&g_free)> folder(
            g_dir_make_tmp("vermilion-probe-XXXXXX", nullptr), &g_free);
        ASSERT_NE(folder, nullptr);
        root_ = folder.get();
    }

    void TearDown() override {
        probe_.reset();
        std::error_code error;
        fs::remove_all(root_, error);
    }

    std::string at(const std::string& name) const { return (fs::path(root_) / name).string(); }

    std::string write_file(const std::string& name, const std::string& bytes) {
        const std::string path = at(name);
        std::ofstream(path, std::ios::binary) << bytes;
        return path;
    }

    // Starts probe_ on `path`; the callbacks note every percent and the result.
    void start(const std::string& path, unsigned progress_ms = FileProbe::kProgressMs) {
        probe_ = std::make_unique<FileProbe>(
            path,
            FileProbe::Callbacks{[this](int percent) { percents_.push_back(percent); },
                                 [this](const FileProbe::Result& result) {
                                     ++finished_;
                                     result_ = result;
                                 }},
            progress_ms);
    }

    bool wait() {
        return pump_until([this] { return finished_ > 0; });
    }

    std::string root_;
    std::unique_ptr<FileProbe> probe_;
    std::vector<int> percents_;
    int finished_ = 0;
    std::optional<FileProbe::Result> result_;
};

TEST_F(FileProbeTest, ScansTheWholeFile) {
    const std::string text = sample_text(30000);
    start(write_file("mixed.txt", text));
    ASSERT_TRUE(wait());
    ASSERT_TRUE(result_->ok) << result_->error;
    TextScanner scanner;
    scanner.feed(text.data(), text.size());
    const ScanResult expected = scanner.finish();
    EXPECT_EQ(result_->scan.size, text.size());
    EXPECT_EQ(result_->scan.hash, expected.hash);
    EXPECT_EQ(result_->scan.hash, vermilion::hash_bytes(text.data(), text.size()));
    EXPECT_EQ(result_->scan.endings.crlf, expected.endings.crlf);
    EXPECT_EQ(result_->scan.endings.lf, expected.endings.lf);
    EXPECT_TRUE(result_->scan.mixed_line_endings);
    EXPECT_EQ(result_->scan.longest_line, expected.longest_line);
    EXPECT_FALSE(result_->scan.binary);
    EXPECT_EQ(result_->error, "");
    EXPECT_EQ(finished_, 1);
}

// F1: the scan keeps the very bytes it read and the file's time at the open, so its stamp is the
// stamp of those bytes. 1797033600 is 2026-12-12 00:00:00 UTC.
TEST_F(FileProbeTest, KeepsTheBytesItScannedAndTheirTime) {
    const std::string text = sample_text(30000);
    const std::string path = write_file("kept.txt", text);
    const struct timespec times[2] = {{1797033600, 0}, {1797033600, 123456789}};
    ASSERT_EQ(utimensat(AT_FDCWD, path.c_str(), times, 0), 0);
    start(path);
    ASSERT_TRUE(wait());
    ASSERT_TRUE(result_->ok) << result_->error;
    ASSERT_NE(result_->scan.bytes, nullptr);
    EXPECT_TRUE(*result_->scan.bytes == text);
    EXPECT_EQ(result_->scan.mtime_us, std::int64_t{1797033600123456});
    const vermilion::FileStamp stamp = vermilion::file_stamp(result_->scan);
    EXPECT_EQ(stamp.mtime_us, std::int64_t{1797033600123456});
    EXPECT_EQ(stamp.size, text.size());
    EXPECT_EQ(stamp.hash, vermilion::hash_bytes(text.data(), text.size()));
    EXPECT_FALSE(stamp.time_only);
}

// Every byte is kept, NUL bytes and bytes that are not text included.
TEST_F(FileProbeTest, KeepsEveryByteOfABinaryFile) {
    const std::string bytes("\xEF\xBB\xBF"
                            "a\0b\r\n\xFF\0",
                            10);
    start(write_file("binary.bin", bytes));
    ASSERT_TRUE(wait());
    ASSERT_TRUE(result_->ok) << result_->error;
    EXPECT_TRUE(result_->scan.binary);
    ASSERT_NE(result_->scan.bytes, nullptr);
    EXPECT_TRUE(*result_->scan.bytes == bytes);
    EXPECT_EQ(result_->scan.size, 10u);
}

TEST_F(FileProbeTest, EmptyFileHasNoProgress) {
    start(write_file("empty.txt", ""), 1);
    ASSERT_TRUE(wait());
    ASSERT_TRUE(result_->ok);
    EXPECT_EQ(result_->scan.size, 0u);
    ASSERT_NE(result_->scan.bytes, nullptr);
    EXPECT_TRUE(result_->scan.bytes->empty());
    pump_for(20);
    EXPECT_TRUE(percents_.empty());
}

TEST_F(FileProbeTest, FifoIsRefusedAtOnce) {
    const std::string path = at("pipe");
    ASSERT_EQ(mkfifo(path.c_str(), 0600), 0);
    start(path);
    ASSERT_TRUE(wait());
    EXPECT_FALSE(result_->ok);
    EXPECT_EQ(result_->error, "Could not read " + path + ": Not a regular file");
    EXPECT_EQ(result_->scan.bytes, nullptr);
    EXPECT_EQ(result_->scan.mtime_us, 0);
}

TEST_F(FileProbeTest, LinkToADeviceIsRefused) {
    const std::string path = at("zero");
    ASSERT_EQ(symlink("/dev/zero", path.c_str()), 0);
    start(path);
    ASSERT_TRUE(wait());
    EXPECT_FALSE(result_->ok);
    EXPECT_EQ(result_->error, "Could not read " + path + ": Not a regular file");
}

TEST_F(FileProbeTest, FolderIsRefused) {
    start(root_);
    ASSERT_TRUE(wait());
    EXPECT_FALSE(result_->ok);
    EXPECT_EQ(result_->error, "Could not read " + root_ + ": " + g_strerror(EISDIR));
}

TEST_F(FileProbeTest, MissingFileIsAnError) {
    const std::string path = at("missing.txt");
    start(path);
    ASSERT_TRUE(wait());
    EXPECT_FALSE(result_->ok);
    EXPECT_EQ(result_->error, "Could not read " + path + ": " + g_strerror(ENOENT));
}

TEST_F(FileProbeTest, ProgressRisesAndChangesEachTime) {
    // 24 MB looked at every millisecond: the scan takes far longer than that.
    start(write_file("large.txt", sample_text(1200000)), 1);
    ASSERT_TRUE(wait());
    ASSERT_TRUE(result_->ok);
    EXPECT_GE(percents_.size(), 10u); // looked at every millisecond, not every 100
    ASSERT_FALSE(percents_.empty());
    for (std::size_t i = 0; i < percents_.size(); ++i) {
        EXPECT_GE(percents_[i], 0);
        EXPECT_LE(percents_[i], 100);
        if (i > 0) {
            EXPECT_GT(percents_[i], percents_[i - 1]);
        }
    }
    EXPECT_GE(percents_.back(), 50); // a millisecond's progress is far less than half of it
    const std::size_t seen = percents_.size();
    pump_for(20);
    EXPECT_EQ(percents_.size(), seen); // nothing after the end
}

TEST(FileProbePercent, IsRoundedDownAndCapped) {
    EXPECT_EQ(FileProbe::percent_of(0, 10), 0);
    EXPECT_EQ(FileProbe::percent_of(5, 10), 50);
    EXPECT_EQ(FileProbe::percent_of(1, 3), 33);
    EXPECT_EQ(FileProbe::percent_of(2, 3), 66);
    EXPECT_EQ(FileProbe::percent_of(10, 10), 100);
    EXPECT_EQ(FileProbe::percent_of(20, 10), 100);
    EXPECT_EQ(FileProbe::percent_of(7, 0), 0);
    EXPECT_EQ(FileProbe::percent_of(1, 1000), 0);
    EXPECT_EQ(FileProbe::percent_of(999, 1000), 99);
}

TEST_F(FileProbeTest, NoProgressAfterTheEnd) {
    // A probe kept after its end: the read of ten bytes ends long before the first look at the
    // progress, 200 ms in, and that look must not come.
    start(write_file("ten.txt", "0123456789"), 200);
    ASSERT_TRUE(wait());
    ASSERT_TRUE(result_->ok);
    const std::size_t seen = percents_.size();
    pump_for(500);
    EXPECT_EQ(percents_.size(), seen);
    EXPECT_EQ(finished_, 1);
}

TEST_F(FileProbeTest, DestroyedProbeCallsNothing) {
    start(write_file("large.txt", sample_text(1200000)), 1);
    probe_.reset();
    pump_for(300);
    EXPECT_EQ(finished_, 0);
    EXPECT_TRUE(percents_.empty());
}

TEST_F(FileProbeTest, FinishedMayDestroyTheProbe) {
    const std::string path = write_file("small.txt", "some text\n");
    probe_ = std::make_unique<FileProbe>(
        path,
        FileProbe::Callbacks{[this](int percent) { percents_.push_back(percent); },
                             [this](const FileProbe::Result& result) {
                                 ++finished_;
                                 result_ = result;
                                 probe_.reset();
                             }},
        1);
    ASSERT_TRUE(wait());
    EXPECT_EQ(probe_, nullptr);
    EXPECT_TRUE(result_->ok);
    const std::size_t seen = percents_.size();
    pump_for(20);
    EXPECT_EQ(finished_, 1);
    EXPECT_EQ(percents_.size(), seen);
}

} // namespace
