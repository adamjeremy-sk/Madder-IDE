// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of DocumentLoader on bytes already read (F1, F2), on a real display (they skip without
// one): the text is the bytes, the file is never opened, its location comes back, and the end.

#include <fcntl.h>
#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <sys/inotify.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "core/text_format.h"
#include "ui/document_loader.h"

namespace {

namespace fs = std::filesystem;
using vermilion::TextEncoding;
using vermilion::ui::DocumentLoader;

bool g_display = false;

// Runs the main loop until `done` returns true, for at most five seconds.
bool pump_until(const std::function<bool()>& done) {
    const gint64 end = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < end) {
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

class DocumentLoaderTest : public ::testing::Test {
protected:
    // A critical warning ends the test program: GtkSourceView 5.12 logs one at the end of a load
    // from memory that has no location.
    static void SetUpTestSuite() {
        g_log_set_always_fatal(G_LOG_LEVEL_CRITICAL);
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
        }
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        std::unique_ptr<gchar, decltype(&g_free)> folder(
            g_dir_make_tmp("vermilion-loader-XXXXXX", nullptr), &g_free);
        ASSERT_NE(folder, nullptr);
        root_ = folder.get();
        buffer_ = gtk_source_buffer_new(nullptr);
        gtk_source_buffer_set_implicit_trailing_newline(buffer_, FALSE);
        file_ = gtk_source_file_new();
    }

    void TearDown() override {
        loader_.reset();
        if (file_ != nullptr) {
            g_object_unref(file_);
        }
        if (buffer_ != nullptr) {
            g_object_unref(buffer_);
        }
        std::error_code error;
        fs::remove_all(root_, error);
    }

    std::string at(const std::string& name) const { return (fs::path(root_) / name).string(); }

    std::string write_file(const std::string& name, const std::string& bytes) {
        const std::string path = at(name);
        std::ofstream(path, std::ios::binary) << bytes;
        return path;
    }

    // Gives the source file the location `path`, then starts loader_ on `bytes`.
    void start(const std::string& path, std::shared_ptr<const std::string> bytes,
               TextEncoding encoding = TextEncoding::Utf8,
               unsigned progress_ms = DocumentLoader::kProgressMs) {
        GFile* location = g_file_new_for_path(path.c_str());
        gtk_source_file_set_location(file_, location);
        g_object_unref(location);
        loader_ = std::make_unique<DocumentLoader>(
            buffer_, file_, std::move(bytes), encoding,
            DocumentLoader::Callbacks{
                [this](int percent) { percents_.push_back(percent); },
                [this](DocumentLoader::Outcome outcome, const std::string& error) {
                    ++finished_;
                    outcome_ = outcome;
                    error_ = error;
                }},
            progress_ms);
    }

    bool wait() {
        return pump_until([this] { return finished_ > 0; });
    }

    std::string text() const {
        GtkTextIter begin;
        GtkTextIter end;
        gtk_text_buffer_get_bounds(GTK_TEXT_BUFFER(buffer_), &begin, &end);
        char* raw = gtk_text_buffer_get_text(GTK_TEXT_BUFFER(buffer_), &begin, &end, TRUE);
        std::string result(raw);
        g_free(raw);
        return result;
    }

    // The path of the source file's location, or "" when it has none.
    std::string location_path() const {
        GFile* location = gtk_source_file_get_location(file_); // borrowed
        if (location == nullptr) {
            return std::string();
        }
        char* raw = g_file_get_path(location);
        std::string result(raw != nullptr ? raw : "");
        g_free(raw);
        return result;
    }

    std::string root_;
    GtkSourceBuffer* buffer_ = nullptr;
    GtkSourceFile* file_ = nullptr;
    std::unique_ptr<DocumentLoader> loader_;
    std::vector<int> percents_;
    int finished_ = 0;
    std::optional<DocumentLoader::Outcome> outcome_;
    std::string error_;
};

// The text is the bytes given, not what the file holds, and the file is never opened: inotify
// sees every open of it.
TEST_F(DocumentLoaderTest, LoadsTheBytesWithoutOpeningTheFile) {
    const std::string path = write_file("seen.txt", "what the disk holds now\n");
    const int watch = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    ASSERT_GE(watch, 0);
    ASSERT_GE(inotify_add_watch(watch, path.c_str(), IN_OPEN), 0);
    start(path, std::make_shared<const std::string>("what was checked\n"));
    ASSERT_TRUE(wait());
    EXPECT_EQ(outcome_, DocumentLoader::Outcome::Loaded);
    EXPECT_EQ(text(), "what was checked\n");
    EXPECT_EQ(finished_, 1);
    alignas(struct inotify_event) char events[4096];
    errno = 0;
    EXPECT_EQ(read(watch, events, sizeof events), -1);
    EXPECT_EQ(errno, EAGAIN);
    close(watch);
}

// GtkSourceView clears the location while it loads from memory; it is set again at the end.
TEST_F(DocumentLoaderTest, TheLocationComesBackAtTheEnd) {
    const std::string path = write_file("place.txt", "text\n");
    start(path, std::make_shared<const std::string>("text\n"));
    const std::string during = location_path();
    ASSERT_TRUE(wait());
    EXPECT_EQ(during, "");
    EXPECT_EQ(location_path(), path);
}

// F2: a FIFO put in the file's place cannot hold the load up, since it is never opened.
TEST_F(DocumentLoaderTest, AFifoInTheFilesPlaceDoesNotHoldTheLoad) {
    const std::string path = at("pipe.txt");
    ASSERT_EQ(mkfifo(path.c_str(), 0600), 0);
    start(path, std::make_shared<const std::string>("checked before the swap\n"));
    ASSERT_TRUE(wait());
    EXPECT_EQ(outcome_, DocumentLoader::Outcome::Loaded);
    EXPECT_EQ(text(), "checked before the swap\n");
    EXPECT_EQ(location_path(), path);
}

TEST_F(DocumentLoaderTest, BytesInAnotherEncodingAreConverted) {
    const std::string path = write_file("latin.txt", "x");
    start(path, std::make_shared<const std::string>("caf\xE9\n"), TextEncoding::Latin1);
    ASSERT_TRUE(wait());
    EXPECT_EQ(outcome_, DocumentLoader::Outcome::Loaded);
    EXPECT_EQ(text(), "caf\xC3\xA9\n");
}

TEST_F(DocumentLoaderTest, InvalidBytesLoadWithEscapes) {
    const std::string path = write_file("odd.txt", "x");
    start(path, std::make_shared<const std::string>("a\xFF"
                                                    "b\n"));
    ASSERT_TRUE(wait());
    EXPECT_EQ(outcome_, DocumentLoader::Outcome::LoadedWithInvalidBytes);
    EXPECT_EQ(location_path(), path);
}

// LB-17: half a surrogate pair ended the whole load, and nothing was shown.
TEST_F(DocumentLoaderTest, HalfASurrogatePairLoadsWithEscapes) {
    const std::string path = write_file("broken.txt", "x");
    start(path,
          std::make_shared<const std::string>(std::string("\xFF\xFE"
                                                          "a\0\x00\xD8"
                                                          "b\0\r\0\n\0",
                                                          12)),
          TextEncoding::Utf16Le);
    ASSERT_TRUE(wait());
    EXPECT_EQ(outcome_, DocumentLoader::Outcome::LoadedWithInvalidBytes);
    EXPECT_EQ(text(), "\xEF\xBB\xBF"
                      "a\\ED\\A0\\80b\r\n");
    EXPECT_EQ(location_path(), path);
}

// LB-17: so did a byte that Windows-1252 leaves undefined, in a file reopened as Windows-1252.
TEST_F(DocumentLoaderTest, AnUndefinedWindows1252ByteLoadsWithEscapes) {
    const std::string path = write_file("odd.txt", "x");
    start(path, std::make_shared<const std::string>("caf\xE9 \x81 \x93quoted\x94\n"),
          TextEncoding::Windows1252);
    ASSERT_TRUE(wait());
    EXPECT_EQ(outcome_, DocumentLoader::Outcome::LoadedWithInvalidBytes);
    EXPECT_EQ(text(), "caf\xC3\xA9 \\81 \xE2\x80\x9Cquoted\xE2\x80\x9D\n");
}

TEST_F(DocumentLoaderTest, NoBytesLoadAsAnEmptyText) {
    const std::string path = write_file("none.txt", "on disk\n");
    start(path, nullptr);
    ASSERT_TRUE(wait());
    EXPECT_EQ(outcome_, DocumentLoader::Outcome::Loaded);
    EXPECT_EQ(text(), "");
}

// The progress of a load from memory is the share of the bytes read: it rises, and never past 100.
TEST_F(DocumentLoaderTest, ProgressRisesWithTheBytesRead) {
    std::string big;
    while (big.size() < 4 * 1024 * 1024) {
        big += "a line of plain text to load, and then some more of it\n";
    }
    const std::string path = write_file("big.txt", "x");
    start(path, std::make_shared<const std::string>(big), TextEncoding::Utf8, 1);
    ASSERT_TRUE(wait());
    EXPECT_EQ(outcome_, DocumentLoader::Outcome::Loaded);
    ASSERT_FALSE(percents_.empty());
    for (std::size_t i = 1; i < percents_.size(); ++i) {
        EXPECT_GT(percents_[i], percents_[i - 1]);
    }
    EXPECT_GE(percents_.front(), 0);
    EXPECT_LE(percents_.back(), 100);
    EXPECT_EQ(gtk_text_buffer_get_char_count(GTK_TEXT_BUFFER(buffer_)),
              static_cast<int>(big.size()));
}

TEST_F(DocumentLoaderTest, ADestroyedLoaderCallsNothing) {
    const std::string path = write_file("gone.txt", "x");
    start(path, std::make_shared<const std::string>("text\n"), TextEncoding::Utf8, 1);
    loader_.reset();
    pump_for(100);
    EXPECT_EQ(finished_, 0);
    EXPECT_TRUE(percents_.empty());
}

} // namespace
