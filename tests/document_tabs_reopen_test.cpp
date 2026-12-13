// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of DocumentTabs::reopen (Encoding > Reopen as) on a real display (they skip without one):
// the file is read through a FileProbe first (F1, F2), and a refused file changes nothing.

#include <fcntl.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <sys/stat.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <vector>

#include "core/document_list.h"
#include "core/text_format.h"
#include "core/text_scan.h"
#include "ui/document_tabs.h"
#include "ui/file_probe.h"
#include "vermilion_resources.h"

namespace {

namespace fs = std::filesystem;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::ScanResult;
using vermilion::TextEncoding;
using vermilion::ui::DocumentTabs;

bool g_display = false;

// The test's own folder: the cache (the scheme file is written there) and the files it opens.
std::string& test_root() {
    static std::string root;
    return root;
}

bool pump_until(const std::function<bool()>& done) {
    gint64 end = g_get_monotonic_time() + 5 * G_USEC_PER_SEC;
    while (!done() && g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
    return done();
}

void pump_for(int ms) {
    gint64 end = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
    while (g_get_monotonic_time() < end) {
        g_main_context_iteration(nullptr, FALSE);
        g_usleep(1000);
    }
}

// Writes `bytes` to a file in the test's folder and returns its path.
std::string write_file(const std::string& name, const std::string& bytes) {
    const std::string path = (fs::path(test_root()) / name).string();
    std::ofstream out(path, std::ios::binary);
    out << bytes;
    return path;
}

// What a FileProbe finds in the file at path, as the window gets it before the file opens.
ScanResult probe(const std::string& path) {
    std::optional<ScanResult> found;
    vermilion::ui::FileProbe reading(
        path,
        vermilion::ui::FileProbe::Callbacks{
            [](int) {},
            [&found](const vermilion::ui::FileProbe::Result& result) { found = result.scan; }});
    EXPECT_TRUE(pump_until([&found] { return found.has_value(); }));
    return found.value_or(ScanResult{});
}

// Gives the file at path this modified time, in whole seconds since the Unix epoch.
void set_time(const std::string& path, time_t seconds) {
    const struct timespec times[2] = {{seconds, 0}, {seconds, 0}};
    EXPECT_EQ(utimensat(AT_FDCWD, path.c_str(), times, 0), 0);
}

class TabsReopenTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-reopen-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        if (folder) {
            test_root() = folder.get();
            g_setenv("XDG_CACHE_HOME", test_root().c_str(), TRUE);
        }
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            vermilion_register_resource();
        }
    }

    static void TearDownTestSuite() {
        std::error_code error;
        fs::remove_all(test_root(), error);
    }

    void SetUp() override {
        if (!g_display) {
            GTEST_SKIP() << "no display";
        }
        DocumentTabs::Callbacks callbacks{
            [] {},
            [](DocumentId) {},
            [this](const std::string& line) { messages.push_back(line); },
            [this](const std::string& message, const std::string& detail) {
                failures.push_back(message + " | " + detail);
            },
            [](DocumentId, vermilion::ui::DocumentSaver::Outcome, const std::string&) {},
            [](DocumentId) {},
            {}};
        tabs = std::make_unique<DocumentTabs>(list, callbacks);
    }

    // Opens the file at path with what a probe finds in it, and waits until its load has ended.
    DocumentId open(const std::string& path) {
        const std::optional<DocumentId> id = tabs->add_file(path, "file.txt", probe(path));
        EXPECT_TRUE(id.has_value());
        EXPECT_TRUE(pump_until([this, id] { return quiet(*id); }));
        return id.value_or(0);
    }

    // The page of id neither loads, saves nor is locked.
    bool quiet(DocumentId id) const {
        const vermilion::ui::EditorPage* page = tabs->editor(id); // borrowed
        return page != nullptr && !page->busy();
    }

    DocumentList list;
    std::unique_ptr<DocumentTabs> tabs; // after list, which it uses
    std::vector<std::string> messages;
    std::vector<std::string> failures;
};

// The file is read again and shown in the chosen encoding, which becomes the document's; the
// stamp of the bytes read is the baseline. 1797033600 is 2026-12-12 00:00:00 UTC.
TEST_F(TabsReopenTest, TheFileIsReadAgainInTheChosenEncoding) {
    const std::string path = write_file("cafe.txt", "caf\xC3\xA9\n");
    const DocumentId id = open(path);
    ASSERT_EQ(tabs->editor(id)->text(), "caf\xC3\xA9\n");
    set_time(path, 1797033600);
    tabs->reopen(id, TextEncoding::Latin1);
    ASSERT_TRUE(pump_until(
        [this, id] { return quiet(id) && tabs->editor(id)->text() != "caf\xC3\xA9\n"; }));
    EXPECT_EQ(tabs->editor(id)->text(), "caf\xC3\x83\xC2\xA9\n");
    const vermilion::DocumentRecord* record = list.find(id);
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->format.encoding, TextEncoding::Latin1);
    EXPECT_TRUE(record->encoding_chosen);
    ASSERT_TRUE(tabs->editor(id)->baseline().has_value());
    EXPECT_EQ(tabs->editor(id)->baseline()->stamp.mtime_us, std::int64_t{1797033600000000});
    EXPECT_EQ(tabs->editor(id)->baseline()->stamp.size, 6u);
    EXPECT_TRUE(failures.empty());
}

// F2: a FIFO put in the file's place is refused at once; the text, the format and the tab stay.
TEST_F(TabsReopenTest, AFifoInTheFilesPlaceIsRefusedAndTheTextStays) {
    const std::string path = write_file("swapped.txt", "kept text\n");
    const DocumentId id = open(path);
    ASSERT_EQ(g_unlink(path.c_str()), 0);
    ASSERT_EQ(mkfifo(path.c_str(), 0600), 0);
    tabs->reopen(id, TextEncoding::Latin1);
    ASSERT_TRUE(pump_until([this] { return !failures.empty(); }));
    pump_for(100);
    EXPECT_EQ(failures, (std::vector<std::string>{"Could not reopen “file.txt” | Could not read " +
                                                  path + ": Not a regular file"}));
    EXPECT_EQ(messages.back(), "Could not reopen “file.txt”.");
    ASSERT_NE(tabs->editor(id), nullptr);
    EXPECT_EQ(tabs->editor(id)->text(), "kept text\n");
    EXPECT_TRUE(quiet(id));
    const vermilion::DocumentRecord* record = list.find(id);
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->format.encoding, TextEncoding::Utf8);
    EXPECT_FALSE(record->encoding_chosen);
}

// While the probe reads the file, the page is locked, so the text it replaces cannot be edited.
TEST_F(TabsReopenTest, ThePageIsLockedWhileTheFileIsRead) {
    const std::string path = write_file("locked.txt", "locked\n");
    const DocumentId id = open(path);
    tabs->reopen(id, TextEncoding::Latin1);
    EXPECT_TRUE(tabs->editor(id)->locked());
    EXPECT_TRUE(tabs->editor(id)->busy());
    ASSERT_TRUE(pump_until([this, id] { return quiet(id); }));
    EXPECT_FALSE(tabs->editor(id)->locked());
}

// A second Reopen as while the first one reads the file does nothing.
TEST_F(TabsReopenTest, ASecondReopenWhileTheFileIsReadDoesNothing) {
    const std::string path = write_file("twice.txt", "caf\xC3\xA9\n");
    const DocumentId id = open(path);
    tabs->reopen(id, TextEncoding::Latin1);
    tabs->reopen(id, TextEncoding::Windows1252);
    ASSERT_TRUE(pump_until(
        [this, id] { return quiet(id) && tabs->editor(id)->text() != "caf\xC3\xA9\n"; }));
    EXPECT_EQ(list.find(id)->format.encoding, TextEncoding::Latin1);
}

// Closing the tab while its file is read stops the reopen: nothing is reported afterwards.
TEST_F(TabsReopenTest, ClosingTheTabStopsTheReopen) {
    const std::string path = write_file("closed.txt", "closed\n");
    const DocumentId id = open(path);
    const std::size_t lines = messages.size();
    tabs->reopen(id, TextEncoding::Latin1);
    tabs->close(id);
    pump_for(200);
    EXPECT_TRUE(list.empty());
    EXPECT_EQ(messages.size(), lines);
    EXPECT_TRUE(failures.empty());
}

} // namespace
