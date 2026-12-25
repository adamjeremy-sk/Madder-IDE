// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Document tabs: a notebook with one editor page per DocumentList record, kept in the same order.

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/document_list.h"
#include "core/editor_look.h"
#include "core/text_scan.h"
#include "ui/document_loader.h"
#include "ui/document_observer.h"
#include "ui/editor_page.h"
#include "ui/file_probe.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/gtkx/signal.h"
#include "ui/spell_adapter.h"
#include "ui/spell_checker.h"
#include "ui/status_bar.h"

namespace vermilion::ui {

class DocumentTabs {
public:
    struct Callbacks {
        // The documents, the active tab, a modified flag or the active cursor changed.
        std::function<void()> changed;
        // The user asked to close a tab (close button or middle click); runs from an idle
        // callback, never inside the click itself.
        std::function<void(DocumentId)> close_requested;
        // A line for the status bar's message panel (load progress and results).
        std::function<void(const std::string&)> message;
        // A file could not be loaded; its tab is already closed. Message and detail for a dialog.
        std::function<void(const std::string&, const std::string&)> load_failed;
        // A save of document id ended (the error text when Failed). Runs inside the save's own
        // callback: the receiver must not close the tab from there.
        std::function<void(DocumentId, DocumentSaver::Outcome, const std::string&)> saved;
        // A load or a save has ended, or the file of a save was read back late: the page may be
        // quiet now, and a look at its file may have been waiting for that. Runs from the main
        // loop.
        std::function<void(DocumentId)> settled;
        // The first load of a file that add_file() opened has ended well (after its "Opened" line
        // on the status bar), also read-only: not after a failed load, Reopen as or a reload from
        // disk. May be empty. Runs from the main loop.
        std::function<void(DocumentId)> opened;
        // The file of a save that had ended without an answer has been read back
        // (EditorPage::read_back()). May be empty. Runs from the main loop.
        std::function<void(DocumentId)> read_back_late = {};
        // An Undo came after a merge (EditorPage::end_merge): the document's file is to be looked
        // at. May be empty.
        std::function<void(DocumentId)> undone_after_merge = {};
    };

    // list must outlive this object.
    DocumentTabs(DocumentList& list, Callbacks callbacks);
    ~DocumentTabs();

    DocumentTabs(const DocumentTabs&) = delete;
    DocumentTabs& operator=(const DocumentTabs&) = delete;

    GtkWidget* widget() const { return box_.get(); }

    // Sets the listener for the events of document_observer.h, or none (nullptr). Borrowed: it
    // must outlive this object, or be removed first.
    void set_observer(DocumentObserver* observer) { observer_ = observer; }

    // Adds an untitled document in a new tab and makes it active.
    void add_untitled();

    // Opens the file at path (absolute) in a new tab, titled title, and loads the bytes that scan
    // read from it (a scan by FileProbe, with ScanResult::bytes) with the scanned format, without
    // opening the file again; their stamp is the document's baseline once the load ends (F1). The
    // tab cannot be edited until the load ends. A binary file opens read-only. Returns the new
    // document's id. If the path is already open, its tab is selected instead and nothing is
    // returned. With `behind`, the tab goes to that place among the tabs (past the end means last)
    // and the active tab and the keyboard stay where they are, unless no document is open.
    std::optional<DocumentId> add_file(const std::string& path, const std::string& title,
                                       const ScanResult& scan,
                                       std::optional<std::size_t> behind = std::nullopt);

    // A document rebuilt from a recovery copy (M2.2c STEP 5).
    struct Recovered {
        // The local path of the file the copy belongs to; nothing for an untitled copy.
        std::optional<std::string> path;
        TextFormat format;
        bool mixed_line_endings = false;
        // The file's time the copy's text was based on (the header's file-mtime), when recorded.
        std::optional<std::int64_t> file_mtime_us;
        // UTF-8 without NUL, at most kRecoveryMaxFileBytes; the caller has checked it.
        std::string text;
    };

    // Adds the document in a new tab, makes it active and returns its id. It is modified, has no
    // undo history and no recovery copy of its own yet (the controller adopts the old one); the
    // observer is told nothing. With a path that is not open it is that file's document, with the
    // copy's format; its first save to that file checks the file's time against file_mtime_us.
    // With no path, or a path that another tab has open, it is an untitled document (the next
    // free "Untitled N"). The insert of the text is timed in the log.
    DocumentId add_recovered(Recovered recovered);

    // Encoding > Reopen as: reads the document's file again through a FileProbe (a FIFO, a device
    // or a folder in its place is refused, F2) and loads exactly the bytes it read with this
    // encoding, which becomes the document's; their stamp is the baseline (F1). The page is locked
    // while the file is read, and its text and format change only once the probe has read it. A
    // probe that fails leaves the text and the format as they were, unlocks the page and gives
    // Callbacks::load_failed "Could not reopen \u201cT\u201d" (T the title) with the reason; a
    // failed load closes the tab like a failed open. Nothing happens for an unknown document, an
    // untitled one or a busy page; closing the tab stops the reopen.
    void reopen(DocumentId id, TextEncoding encoding);

    // Reloads the document from its file because the file changed on disk. scan is the scan of the
    // new content (by FileProbe, with its bytes): the text becomes exactly those bytes and their
    // stamp the baseline, as in add_file(). The text is replaced (the undo history is cleared by
    // the load), the cursor and the scroll position are kept, and message replaces the usual
    // "loaded" line on the status bar when the load has ended. The encoding stays as it is when
    // the user chose it with Reopen as (core/reload_format.h). The document stops counting as
    // deleted on disk. False, and nothing changes, for an unknown document, an untitled one or a
    // page that loads, saves or is locked.
    bool reload(DocumentId id, const ScanResult& scan, const std::string& message);

    // The document's text now counts as edited: its modified flag turns on (the tab shows the
    // unsaved mark, and crash recovery is told of an edit). Nothing for an unknown id.
    void mark_modified(DocumentId id);

    // The document was just marked deleted_on_disk in the list: shows the mark on its tab, tells
    // the observer (a recovery copy of the text) and the window. Nothing for an unknown id.
    void note_deleted_on_disk(DocumentId id);

    // A page was locked or unlocked from outside: tells the window, whose commands follow.
    void note_lock();

    // The document's deleted_on_disk mark was just cleared in the list while it kept its text (its
    // file came back): refreshes its tab and tells the window (its commands follow). The observer
    // is not told: the text keeps its recovery copy while it has unsaved changes. Nothing for an
    // unknown id.
    void note_back_on_disk(DocumentId id);

    // Closes the tab without asking; an unknown id is ignored.
    void close(DocumentId id);

    // Shows the record's current title, path and modified flag on its tab (after Save As).
    void refresh_tab(DocumentId id);

    // Keyboard order: wraps around at either end.
    void select_next();
    void select_previous();

    // Selects the tab of id, if it exists.
    void select(DocumentId id);

    // Marks the tab of `id` as the last one the person was in, the one that Rearview Diff compares
    // with (LB-41): a small corner at its top left and a line in its tooltip. The tab that had the
    // mark loses it; nothing, or an unknown id, marks none.
    void set_last_tab(std::optional<DocumentId> id);

    std::optional<CursorStatus> active_status() const;

    // The active document's editor page, or nullptr in the blank window (borrowed).
    EditorPage* active_editor() const;

    // The editor page of id, or nullptr (borrowed).
    EditorPage* editor(DocumentId id) const;

    // The look of the editor pages (core/editor_look.h): kept, given to every page that is open
    // now and to every page made later, and the window is told (the status bar shows the tab
    // width). Until the first call the pages have the default look. The code is in
    // document_tabs_look.cpp.
    void set_look(const EditorLook& look);
    const EditorLook& look() const { return look_; }

    // Spell checking (LB-34): every page, open now or made later, gets an adapter and the spelling
    // entries of its right-click menu on `checker` (borrowed: it must outlive this object), or
    // none with nullptr. The code is in document_tabs_spelling.cpp.
    void set_spell_checker(SpellChecker* checker);

    // The spelling adapter of id, or of the active document; nullptr without one (borrowed).
    SpellAdapter* spelling(DocumentId id) const;
    SpellAdapter* active_spelling() const;

private:
    struct Page;

    // A press on a background tab's close button: the notebook selects that tab on the press,
    // before the button sees the click, so the document active before the press is kept here.
    struct ClosePress {
        DocumentId closing = 0;
        DocumentId active_before = 0;
    };

    GtkNotebook* notebook() const;
    Page* find_page(DocumentId id) const;
    Page* find_page_by_widget(GtkWidget* widget) const;
    // Makes the page of a document that the list holds; its tab goes to `behind` and is not
    // selected, or goes last and is.
    Page& create_page(DocumentId id, std::optional<std::size_t> behind = std::nullopt);
    void on_modified(DocumentId id, bool modified);
    void on_edited(DocumentId id);
    void on_load_progress(DocumentId id, int percent);
    void on_loaded(DocumentId id, DocumentLoader::Outcome outcome, const std::string& error);
    void on_save_progress(DocumentId id, int percent);
    void on_saved(DocumentId id, DocumentSaver::Outcome outcome, const std::string& error);
    void on_read_back_late(DocumentId id);
    void report_baseline(DocumentId id);
    void on_reopen_probed(DocumentId id, TextEncoding encoding, const FileProbe::Result& result);
    void on_press(double x, double y);
    void refresh_label(Page& page);
    void attach_spelling(Page& page);
    void notify_if_active(DocumentId id);
    void on_page_changed();
    void select_active();
    void select_relative(int step, bool wrap);
    void request_close(DocumentId id);
    static void run_pending_closes(gpointer data);

    DocumentList& list_;
    Callbacks callbacks_;
    // What a reload from disk remembers until its load has ended: the status line and the view.
    struct PendingReload {
        std::string message;
        EditorPage::ViewPosition view;
    };
    std::map<DocumentId, PendingReload> reloads_;
    // The probes of Reopen as, while they read the file.
    std::map<DocumentId, std::unique_ptr<FileProbe>> reopens_;
    DocumentObserver* observer_ = nullptr;
    // The look that every new page gets (set_look).
    EditorLook look_;
    SpellChecker* spell_ = nullptr;  // borrowed; set_spell_checker()
    gtkx::ObjectPtr<GtkWidget> box_; // holds the notebook; sees presses before the notebook
    gtkx::ObjectPtr<GtkWidget> notebook_;
    std::vector<std::unique_ptr<Page>> pages_;
    std::vector<DocumentId> pending_closes_;
    guint idle_id_ = 0;
    bool changing_ = false; // true while this object removes or inserts a page itself
    std::optional<ClosePress> close_press_;
    std::optional<DocumentId> last_tab_; // set_last_tab()
    gtkx::SignalConnection page_changed_;
    gtkx::SignalConnection reordered_;
    gtkx::SignalConnection pressed_;
};

} // namespace vermilion::ui
