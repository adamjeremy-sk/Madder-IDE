// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests of the baseline after a save, on a real display (they skip without one): the file is read
// back and compared with the text, so a write right after the save never becomes the baseline (F1).

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>
#include <sys/stat.h>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/baseline.h"
#include "core/document_list.h"
#include "core/file_hash.h"
#include "core/text_format.h"
#include "core/text_scan.h"
#include "ui/document_observer.h"
#include "ui/document_tabs.h"
#include "ui/file_probe.h"
#include "vermilion_resources.h"

namespace {

namespace fs = std::filesystem;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::ScanResult;
using vermilion::ui::DocumentTabs;
using vermilion::ui::EditorPage;

bool g_display = false;

// The test's own folder: the cache (the scheme file is written there) and the files it saves.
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

// The file's modified time in microseconds, as GIO and RegularFile give it.
std::int64_t mtime_us(const std::string& path) {
    struct stat info;
    EXPECT_EQ(stat(path.c_str(), &info), 0);
    return static_cast<std::int64_t>(info.st_mtim.tv_sec) * 1000000 + info.st_mtim.tv_nsec / 1000;
}

// Notes the file times the tabs report; `on_saved` runs when a save has written the file, before
// the tabs read it back.
class SaveObserver : public vermilion::ui::DocumentObserver {
public:
    void document_edited(DocumentId /*id*/, std::uint64_t /*chars*/) override {}
    void document_modified(DocumentId /*id*/, bool /*modified*/) override {}
    void document_saved(DocumentId /*id*/) override {
        if (on_saved) {
            on_saved();
        }
    }
    void document_reloading(DocumentId /*id*/) override {}
    void document_synced(DocumentId id, std::optional<std::int64_t> file_mtime_us) override {
        synced.emplace_back(id, file_mtime_us);
    }
    void document_deleted_on_disk(DocumentId /*id*/, std::uint64_t /*chars*/) override {}
    void document_closing(DocumentId /*id*/) override {}

    std::function<void()> on_saved;
    std::vector<std::pair<DocumentId, std::optional<std::int64_t>>> synced;
};

class TabsSaveTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-save-XXXXXX", nullptr);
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
            [](const std::string&) {},
            [](const std::string&, const std::string&) {},
            [this](DocumentId, vermilion::ui::DocumentSaver::Outcome outcome, const std::string&) {
                outcomes.push_back(outcome);
            },
            [this](DocumentId) { ++settled; },
            {}};
        tabs = std::make_unique<DocumentTabs>(list, callbacks);
        tabs->set_observer(&observer);
    }

    void TearDown() override {
        if (tabs) {
            tabs->set_observer(nullptr);
        }
    }

    // Opens the file at path with what a probe finds in it, and waits until its load has ended.
    DocumentId open(const std::string& path) {
        const std::optional<DocumentId> id = tabs->add_file(path, "file.txt", probe(path));
        EXPECT_TRUE(id.has_value());
        EXPECT_TRUE(pump_until([this, id] {
            const EditorPage* page = tabs->editor(*id); // borrowed
            return page != nullptr && !page->busy() && settled > 0;
        }));
        return id.value_or(0);
    }

    // Adds `more` at the end of the text, then saves the document to its own file in its own
    // format and waits until the tabs have settled after the save.
    void edit_and_save(DocumentId id, const std::string& more) {
        EditorPage* page = tabs->editor(id); // borrowed
        ASSERT_NE(page, nullptr);
        GtkTextIter end;
        gtk_text_buffer_get_end_iter(GTK_TEXT_BUFFER(page->buffer()), &end);
        gtk_text_buffer_insert(GTK_TEXT_BUFFER(page->buffer()), &end, more.c_str(), -1);
        const vermilion::DocumentRecord* record = list.find(id);
        ASSERT_NE(record, nullptr);
        const int before = settled;
        page->save(record->path, record->format, false);
        ASSERT_TRUE(pump_until([this, before] { return settled > before; }));
    }

    DocumentList list;
    SaveObserver observer;
    std::unique_ptr<DocumentTabs> tabs; // after list and observer, which it uses
    std::vector<vermilion::ui::DocumentSaver::Outcome> outcomes;
    int settled = 0;
};

// The baseline after a save is the stamp of the bytes the save wrote, read back from the file.
TEST_F(TabsSaveTest, ASaveTakesTheStampOfWhatItWrote) {
    const std::string path = write_file("saved.txt", "one\n");
    const DocumentId id = open(path);
    edit_and_save(id, "two\n");
    ASSERT_EQ(outcomes, (std::vector<vermilion::ui::DocumentSaver::Outcome>{
                            vermilion::ui::DocumentSaver::Outcome::Saved}));
    const std::string written = "one\ntwo\n";
    const std::optional<vermilion::Baseline>& baseline = tabs->editor(id)->baseline();
    ASSERT_TRUE(baseline.has_value());
    EXPECT_EQ(baseline->path, path);
    EXPECT_EQ(baseline->stamp.size, written.size());
    EXPECT_EQ(baseline->stamp.hash, vermilion::hash_bytes(written.data(), written.size()));
    EXPECT_EQ(baseline->stamp.mtime_us, mtime_us(path));
    ASSERT_FALSE(observer.synced.empty());
    EXPECT_EQ(observer.synced.back(),
              std::make_pair(id, std::optional<std::int64_t>(mtime_us(path))));
}

// A file in another encoding with other line ends is read back in its own format.
TEST_F(TabsSaveTest, ASaveInItsOwnFormatIsReadBackInIt) {
    const std::string path = write_file("latin.txt", "caf\xE9\r\n");
    const DocumentId id = open(path);
    ASSERT_EQ(list.find(id)->format.line_ending, vermilion::LineEnding::CrLf);
    edit_and_save(id, "na\xC3\xAFve\r\n");
    const std::string written = "caf\xE9\r\nna\xEFve\r\n";
    const std::optional<vermilion::Baseline>& baseline = tabs->editor(id)->baseline();
    ASSERT_TRUE(baseline.has_value());
    EXPECT_EQ(baseline->stamp.size, written.size());
    EXPECT_EQ(baseline->stamp.hash, vermilion::hash_bytes(written.data(), written.size()));
}

// F1: something writes over the file between the end of the save and the read back. The page
// keeps its text, its baseline matches no file, so the next look finds the change, and the
// observer gets no time.
TEST_F(TabsSaveTest, AWriteRightAfterTheSaveIsNotTheBaseline) {
    const std::string path = write_file("forged.txt", "one\n");
    const DocumentId id = open(path);
    observer.on_saved = [] { write_file("forged.txt", "written over\n"); };
    edit_and_save(id, "two\n");
    EXPECT_EQ(tabs->editor(id)->text(), "one\ntwo\n");
    const std::optional<vermilion::Baseline>& baseline = tabs->editor(id)->baseline();
    ASSERT_TRUE(baseline.has_value());
    EXPECT_EQ(baseline->path, path);
    EXPECT_EQ(baseline->stamp.mtime_us, 0);
    EXPECT_EQ(baseline->stamp.size, 0u);
    EXPECT_FALSE(baseline->stamp.hash.has_value());
    vermilion::DiskState disk;
    disk.exists = true;
    disk.mtime_us = mtime_us(path);
    disk.size = 13;
    EXPECT_TRUE(vermilion::changed_since_baseline(*baseline, disk));
    ASSERT_FALSE(observer.synced.empty());
    EXPECT_EQ(observer.synced.back(), std::make_pair(id, std::optional<std::int64_t>()));
}

// A file that is gone right after the save leaves the page without a baseline.
TEST_F(TabsSaveTest, AFileGoneRightAfterTheSaveLeavesNoBaseline) {
    const std::string path = write_file("gone.txt", "one\n");
    const DocumentId id = open(path);
    observer.on_saved = [path] {
        std::error_code error;
        fs::remove(path, error);
    };
    edit_and_save(id, "two\n");
    EXPECT_FALSE(tabs->editor(id)->baseline().has_value());
    ASSERT_FALSE(observer.synced.empty());
    EXPECT_EQ(observer.synced.back(), std::make_pair(id, std::optional<std::int64_t>()));
}

// After a save, the baseline is the file as written: a change on disk afterwards stops the next
// save, which asks first (ChangedOnDisk) and writes nothing.
TEST_F(TabsSaveTest, AChangeAfterTheSaveStopsTheNextSave) {
    const std::string path = write_file("next.txt", "one\n");
    const DocumentId id = open(path);
    edit_and_save(id, "two\n");
    write_file("next.txt", "changed by someone else\n");
    EditorPage* page = tabs->editor(id); // borrowed
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(GTK_TEXT_BUFFER(page->buffer()), &end);
    gtk_text_buffer_insert(GTK_TEXT_BUFFER(page->buffer()), &end, "three\n", -1);
    page->save(path, list.find(id)->format, false);
    ASSERT_TRUE(pump_until([this] { return outcomes.size() == 2u; }));
    EXPECT_EQ(outcomes.back(), vermilion::ui::DocumentSaver::Outcome::ChangedOnDisk);
    std::ifstream in(path, std::ios::binary);
    const std::string on_disk((std::istreambuf_iterator<char>(in)),
                              std::istreambuf_iterator<char>());
    EXPECT_EQ(on_disk, "changed by someone else\n");
}

} // namespace
