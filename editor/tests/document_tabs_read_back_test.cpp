// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Tests for the end of a save in DocumentTabs and EditorPage: the file is read back and compared
// with the text before the save counts (LB-49). On a real display (the tests skip without one).

#include <glib.h>
#include <gtest/gtest.h>
#include <gtk/gtk.h>
#include <gtksourceview/gtksource.h>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "core/baseline.h"
#include "core/document_list.h"
#include "core/file_hash.h"
#include "core/saved_check.h"
#include "core/text_format.h"
#include "core/text_scan.h"
#include "test_resource.h"
#include "ui/document_observer.h"
#include "ui/document_tabs.h"
#include "ui/file_probe.h"

namespace {

namespace fs = std::filesystem;
using vermilion::DocumentId;
using vermilion::DocumentList;
using vermilion::ScanResult;
using vermilion::ui::DocumentTabs;
using vermilion::ui::EditorPage;
using Outcome = vermilion::ui::DocumentSaver::Outcome;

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

// Runs the main loop for `ms` milliseconds.
void pump_for(int ms) {
    const gint64 end = g_get_monotonic_time() + static_cast<gint64>(ms) * 1000;
    pump_until([end] { return g_get_monotonic_time() >= end; });
}

// On a worker thread: waits until the test says so.
void wait_for(const std::atomic<bool>& go) {
    while (!go) {
        g_usleep(1000);
    }
}

// Notes the file times the tabs report, and the saves they tell of.
class SaveObserver : public vermilion::ui::DocumentObserver {
public:
    void document_edited(DocumentId /*id*/, std::uint64_t /*chars*/) override { told += 'e'; }
    void document_modified(DocumentId /*id*/, bool /*modified*/) override {}
    void document_saved(DocumentId /*id*/) override {
        ++saves;
        told += 's';
    }
    void document_reloading(DocumentId /*id*/) override {}
    void document_synced(DocumentId id, std::optional<std::int64_t> file_mtime_us) override {
        synced.emplace_back(id, file_mtime_us);
    }
    void document_deleted_on_disk(DocumentId /*id*/, std::uint64_t /*chars*/) override {}
    void document_closing(DocumentId /*id*/) override {}

    int saves = 0;
    std::string told; // 'e' for each edit, 's' for each save, in their order
    std::vector<std::pair<DocumentId, std::optional<std::int64_t>>> synced;
};

class TabsReadBackTest : public ::testing::Test {
protected:
    static void SetUpTestSuite() {
        gchar* made = g_dir_make_tmp("vermilion-tabs-read-back-XXXXXX", nullptr);
        std::unique_ptr<gchar, decltype(&g_free)> folder(made, &g_free);
        if (folder) {
            test_root() = folder.get();
            g_setenv("XDG_CACHE_HOME", test_root().c_str(), TRUE);
        }
        g_display = gtk_init_check();
        if (g_display) {
            gtk_source_init();
            test_resource::register_once();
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
            {},
            [this](DocumentId) { ++late; }};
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

    // `disk` runs on the worker thread when a save has written the file, before it is read back.
    void after_write(DocumentId id, std::function<void()> disk,
                     unsigned limit_ms = vermilion::ui::kReadBackLimitMs) {
        tabs->editor(id)->set_saved_checker(
            [disk = std::move(disk)](const std::string& path, const std::string& text,
                                     const vermilion::TextFormat& format) {
                if (disk) {
                    disk();
                }
                return vermilion::check_saved_file(path, text, format);
            },
            limit_ms);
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
    int late = 0;
};

// What a save writes is what is read back in every format, or each save in it would be told as one
// that went wrong (LB-49): every encoding with every line ending, with and without a byte-order
// mark, and every kind of line end in the text.
TEST_F(TabsReadBackTest, EveryFormatReadsBackTheSame) {
    const std::string path = write_file("formats.txt", "one\n");
    const DocumentId id = open(path);
    EditorPage* page = tabs->editor(id); // borrowed
    int saves = 0;
    for (const vermilion::TextEncoding encoding :
         {vermilion::TextEncoding::Utf8, vermilion::TextEncoding::Utf16Le,
          vermilion::TextEncoding::Utf16Be, vermilion::TextEncoding::Windows1252,
          vermilion::TextEncoding::Latin1}) {
        for (const vermilion::LineEnding ending :
             {vermilion::LineEnding::Lf, vermilion::LineEnding::CrLf, vermilion::LineEnding::Cr}) {
            for (const char* text :
                 {"plain", "one\ntwo\n", "a\r\nb\rc\n\n\r\n", "caf\xC3\xA9 \n", ""}) {
                for (const char* mark : {"", "\xEF\xBB\xBF"}) {
                    const bool wide = encoding == vermilion::TextEncoding::Utf8 ||
                                      encoding == vermilion::TextEncoding::Utf16Le ||
                                      encoding == vermilion::TextEncoding::Utf16Be;
                    if (*mark != 0 && !wide) {
                        continue; // the encoding has no such character
                    }
                    const std::string whole = std::string(mark) + text;
                    gtk_text_buffer_set_text(GTK_TEXT_BUFFER(page->buffer()), whole.c_str(), -1);
                    vermilion::TextFormat format = list.find(id)->format;
                    format.encoding = encoding;
                    format.line_ending = ending;
                    outcomes.clear();
                    const int before = settled;
                    page->save(path, format, true);
                    ASSERT_TRUE(pump_until([this, before] { return settled > before; }));
                    EXPECT_EQ(page->read_back(), EditorPage::ReadBack::Same)
                        << vermilion::charset_name(encoding) << " " << static_cast<int>(ending)
                        << " \"" << whole << "\"";
                    ++saves;
                }
            }
        }
    }
    EXPECT_GT(saves, 100);
}

// F1, LB-49: something writes over the file between the end of the save and the read back, or the
// disk keeps something else. The save does not count: the page keeps its text, edited, the file is
// not told as saved (its recovery copy stays), and the baseline is what the file holds.
TEST_F(TabsReadBackTest, AFileThatHoldsSomethingElseIsNotSaved) {
    const std::string path = write_file("forged.txt", "one\n");
    const DocumentId id = open(path);
    after_write(id, [] { write_file("forged.txt", "written over\n"); });
    edit_and_save(id, "two\n");
    EXPECT_EQ(outcomes, std::vector<Outcome>{Outcome::NotKept});
    EXPECT_EQ(tabs->editor(id)->read_back(), EditorPage::ReadBack::Differs);
    EXPECT_EQ(tabs->editor(id)->text(), "one\ntwo\n");
    EXPECT_TRUE(list.find(id)->modified);
    EXPECT_EQ(observer.saves, 0);
    const std::optional<vermilion::Baseline>& baseline = tabs->editor(id)->baseline();
    ASSERT_TRUE(baseline.has_value());
    EXPECT_EQ(baseline->path, path);
    EXPECT_EQ(baseline->stamp.hash, vermilion::hash_bytes("written over\n", 13));
    // The next save goes over it without a question, because nobody else wrote since.
    after_write(id, {});
    edit_and_save(id, "three\n");
    EXPECT_EQ(outcomes, (std::vector<Outcome>{Outcome::NotKept, Outcome::Saved}));
    EXPECT_FALSE(list.find(id)->modified);
    EXPECT_EQ(observer.saves, 1);
}

// A save of a document without edits that goes wrong: its text is in no file now, so it is edited
// and gets a recovery copy.
TEST_F(TabsReadBackTest, AWrongSaveWithoutEditsNeedsARecoveryCopy) {
    const DocumentId id = open(write_file("clean.txt", "one\n"));
    after_write(id, [] { write_file("clean.txt", "wrong\n"); });
    observer.told.clear();
    edit_and_save(id, "");
    EXPECT_TRUE(list.find(id)->modified);
    EXPECT_EQ(observer.told, "e");
}

// Another program writes a version of its own after a save that went wrong: the next save asks.
TEST_F(TabsReadBackTest, AChangeAfterAWrongSaveStillAsks) {
    const DocumentId id = open(write_file("later.txt", "one\n"));
    after_write(id, [] { write_file("later.txt", "wrong\n"); });
    edit_and_save(id, "two\n");
    after_write(id, {});
    write_file("later.txt", "the work of somebody else\n");
    edit_and_save(id, "three\n");
    EXPECT_EQ(outcomes, (std::vector<Outcome>{Outcome::NotKept, Outcome::ChangedOnDisk}));
}

// A file that is gone right after the save, or cannot be read: the text may exist nowhere else.
TEST_F(TabsReadBackTest, AFileThatCannotBeReadBackIsNotSaved) {
    const std::string path = write_file("gone.txt", "one\n");
    const DocumentId id = open(path);
    after_write(id, [path] {
        std::error_code error;
        fs::remove(path, error);
    });
    edit_and_save(id, "two\n");
    EXPECT_EQ(outcomes, std::vector<Outcome>{Outcome::NotReadBack});
    EXPECT_EQ(tabs->editor(id)->read_back(), EditorPage::ReadBack::Unreadable);
    EXPECT_FALSE(tabs->editor(id)->baseline().has_value());
    EXPECT_TRUE(list.find(id)->modified);
    EXPECT_EQ(observer.saves, 0);
    ASSERT_FALSE(observer.synced.empty());
    EXPECT_EQ(observer.synced.back(), std::make_pair(id, std::optional<std::int64_t>()));
}

// Undo and Redo pass the text of the wrong save: it is in no file, so it never counts as saved.
TEST_F(TabsReadBackTest, UndoNeverMakesAWrongSaveClean) {
    const DocumentId id = open(write_file("undo.txt", "one\n"));
    after_write(id, [] { write_file("undo.txt", "wrong\n"); });
    edit_and_save(id, "two\n");
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(tabs->editor(id)->buffer());
    gtk_text_buffer_insert_at_cursor(buffer, "x", -1);
    gtk_text_buffer_undo(buffer);
    EXPECT_EQ(tabs->editor(id)->text(), "one\ntwo\n");
    EXPECT_TRUE(list.find(id)->modified);
    gtk_text_buffer_undo(buffer);
    EXPECT_TRUE(list.find(id)->modified);
    gtk_text_buffer_redo(buffer);
    EXPECT_TRUE(list.find(id)->modified);
    EXPECT_NE(gtk_text_buffer_get_modified(buffer), FALSE);
}

// The page saves until its file is read back: nobody saves or reloads it before. Its text can be
// edited once the file is written; the document is then edited, with a recovery copy to come, which
// the save's own end does not take away.
TEST_F(TabsReadBackTest, TheSaveLastsUntilTheFileIsReadBack) {
    const DocumentId id = open(write_file("slow.txt", "one\n"));
    EditorPage* page = tabs->editor(id); // borrowed
    const auto written = std::make_shared<std::atomic<bool>>(false);
    const auto go = std::make_shared<std::atomic<bool>>(false);
    after_write(id, [written, go] {
        *written = true;
        wait_for(*go);
    });
    page->save(list.find(id)->path, list.find(id)->format, true);
    EXPECT_FALSE(gtk_text_view_get_editable(GTK_TEXT_VIEW(page->view())));
    ASSERT_TRUE(pump_until([written] { return written->load(); }));
    EXPECT_TRUE(page->saving());
    EXPECT_FALSE(page->quiet());
    EXPECT_TRUE(outcomes.empty());
    EXPECT_TRUE(gtk_text_view_get_editable(GTK_TEXT_VIEW(page->view())));
    gtk_text_buffer_insert_at_cursor(GTK_TEXT_BUFFER(page->buffer()), "late ", -1);
    *go = true;
    ASSERT_TRUE(pump_until([this] { return !outcomes.empty(); }));
    EXPECT_EQ(outcomes, std::vector<Outcome>{Outcome::Saved});
    EXPECT_TRUE(page->quiet());
    EXPECT_TRUE(list.find(id)->modified);
    EXPECT_NE(gtk_text_buffer_get_modified(GTK_TEXT_BUFFER(page->buffer())), FALSE);
    EXPECT_EQ(observer.told.back(), 'e');
}

// A disk that does not answer in time: the document stays edited, because nobody knows what the
// file holds. The answer is taken when it comes: a right one makes it saved, unless the text has
// changed since, and a wrong one leaves it edited.
TEST_F(TabsReadBackTest, ALateAnswerIsStillTaken) {
    enum class Case { Right, RightButEdited, Wrong };
    for (const Case kind : {Case::Right, Case::RightButEdited, Case::Wrong}) {
        const std::string name = "late" + std::to_string(static_cast<int>(kind)) + ".txt";
        outcomes.clear();
        late = 0;
        const DocumentId id = open(write_file(name, "one\n"));
        const auto go = std::make_shared<std::atomic<bool>>(false);
        const auto disk = [go, kind, name] {
            wait_for(*go);
            if (kind == Case::Wrong) {
                write_file(name, "wrong\n");
            }
        };
        after_write(id, disk, 50);
        edit_and_save(id, "two\n");
        EXPECT_EQ(outcomes, std::vector<Outcome>{Outcome::NotReadBack});
        EXPECT_EQ(tabs->editor(id)->read_back(), EditorPage::ReadBack::Unreadable);
        EXPECT_FALSE(tabs->editor(id)->baseline().has_value());
        EXPECT_TRUE(list.find(id)->modified);
        if (kind == Case::RightButEdited) {
            GtkTextBuffer* buffer = GTK_TEXT_BUFFER(tabs->editor(id)->buffer());
            gtk_text_buffer_insert_at_cursor(buffer, "x", -1);
        }
        *go = true;
        ASSERT_TRUE(pump_until([this] { return late == 1; }));
        EXPECT_EQ(tabs->editor(id)->read_back(),
                  kind == Case::Wrong ? EditorPage::ReadBack::Differs : EditorPage::ReadBack::Same);
        EXPECT_TRUE(tabs->editor(id)->baseline().has_value());
        EXPECT_EQ(list.find(id)->modified, kind != Case::Right);
    }
}

// The text has been saved again since: what the first save would have found means nothing now.
TEST_F(TabsReadBackTest, ALateAnswerOfAnEarlierSaveIsDropped) {
    const DocumentId id = open(write_file("twice.txt", "one\n"));
    const auto go = std::make_shared<std::atomic<bool>>(false);
    after_write(id, [go] { wait_for(*go); }, 50);
    edit_and_save(id, "two\n");
    after_write(id, {});
    edit_and_save(id, "three\n");
    EXPECT_EQ(outcomes, (std::vector<Outcome>{Outcome::NotReadBack, Outcome::Saved}));
    *go = true; // the first one compares its older text now
    pump_for(300);
    EXPECT_EQ(tabs->editor(id)->read_back(), EditorPage::ReadBack::Same);
    EXPECT_FALSE(list.find(id)->modified);
    EXPECT_EQ(late, 0);
}

// The answer comes while the next save is being written: that save has its own answer.
TEST_F(TabsReadBackTest, ALateAnswerDuringTheNextSaveIsDropped) {
    const DocumentId id = open(write_file("large.txt", "one\n"));
    const auto go = std::make_shared<std::atomic<bool>>(false);
    after_write(id, [go] { wait_for(*go); }, 50);
    std::string lines; // enough to be written in many parts
    for (int line = 0; line < 20000; ++line) {
        lines += "a line of the text that is saved twice\n";
    }
    edit_and_save(id, lines);
    after_write(id, {});
    *go = true;
    edit_and_save(id, "two\n");
    pump_for(300);
    EXPECT_EQ(outcomes, (std::vector<Outcome>{Outcome::NotReadBack, Outcome::Saved}));
    EXPECT_EQ(late, 0);
    EXPECT_FALSE(list.find(id)->modified);
}

// Keep mine on somebody else's later version takes the bar away, not the fact that the text is in
// no file.
TEST_F(TabsReadBackTest, ABaselineOfOtherBytesKeepsTheDocumentEdited) {
    const DocumentId id = open(write_file("keep.txt", "one\n"));
    after_write(id, [] { write_file("keep.txt", "wrong\n"); });
    edit_and_save(id, "two\n");
    EditorPage* page = tabs->editor(id); // borrowed
    vermilion::FileStamp touched = page->baseline()->stamp;
    ++touched.mtime_us;
    page->set_baseline_stamp(touched);
    EXPECT_EQ(page->read_back(), EditorPage::ReadBack::Differs);
    vermilion::FileStamp other = touched;
    other.hash = 1;
    page->set_baseline_stamp(other);
    EXPECT_EQ(page->read_back(), EditorPage::ReadBack::None);
    GtkTextBuffer* buffer = GTK_TEXT_BUFFER(page->buffer());
    gtk_text_buffer_insert_at_cursor(buffer, "x", -1);
    gtk_text_buffer_undo(buffer);
    gtk_text_buffer_undo(buffer);
    EXPECT_TRUE(list.find(id)->modified);
}

} // namespace
