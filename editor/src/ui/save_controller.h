// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Save, Save As, and the questions before a tab or the window closes with unsaved changes.

#pragma once

#include <gtk/gtk.h>

#include <cstddef>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/document_list.h"
#include "core/external_change.h"
#include "core/open_arguments.h"
#include "ui/background_task.h"
#include "ui/document_saver.h"
#include "ui/document_tabs.h"
#include "ui/glib_timer.h"
#include "ui/gtkx/async_guard.h"
#include "ui/gtkx/object_ptr.h"
#include "ui/look_limit.h"

namespace vermilion::ui {

class SaveController {
public:
    struct Callbacks {
        std::function<void()> changed;                   // a save started or ended
        std::function<void(const std::string&)> message; // a line for the status bar
        // An error for a dialog: message and detail.
        std::function<void(const std::string&, const std::string&)> error;
        // A read-only look at the document's file (ExternalChangeController::look): calls done
        // once with what it found, or never when the window is going away.
        std::function<void(DocumentId, std::function<void(FileLook)>)> look;
        // A save gave a document a new file (Save As to another name, the first save of an
        // untitled document, also from the question at a close or a quit): the new path, after the
        // "Saved" line. Not for a save to the document's own file. May be empty.
        std::function<void(const std::string&)> named;
        // The file of a save holds something else than what was saved (LB-49): the document is
        // still edited, and this shows why. May be empty.
        std::function<void(DocumentId)> not_as_saved = {};
        // Show Diff on the question about undecided places: the document against its file. May be
        // empty.
        std::function<void(DocumentId)> show_diff = {};
    };

    // parent, list and tabs are borrowed and must outlive this object. look_limit_ms: how long a
    // look may take before a close or a quit goes on without it (the tests pass shorter limits).
    SaveController(GtkWindow* parent, DocumentList& list, DocumentTabs& tabs, Callbacks callbacks,
                   unsigned look_limit_ms = kLookLimitMs);
    ~SaveController();

    SaveController(const SaveController&) = delete;
    SaveController& operator=(const SaveController&) = delete;

    // File > Save: Save As for an untitled document. done (optional) gets true once the document is
    // saved, its file read back and right, and nothing was changed meanwhile: only then may a tab
    // or the window close. While places of a merge wait for a choice (EditorPage::undecided()) it
    // asks first, since the file's version of them would go: Save Anyway, Show Diff or Cancel.
    void save(DocumentId id, std::function<void(bool)> done = {});

    // File > Save As: asks for a name, then saves there (save_to).
    void save_as(DocumentId id, std::function<void(bool)> done = {});

    // Save As with the name chosen (an absolute path): the path is looked at on a worker thread
    // first (LB-25). A name inside an open encrypted project (PathLook::place) is refused with an
    // error and a status line (encrypted_save_refusal in core/encrypted_messages.h), and its entry
    // leaves GTK's list of recent files (ui/recent_forget.h), which the dialog may have made;
    // nothing is written. A name that another tab shows is refused (already_open_error).
    // Otherwise the document is saved there. done (optional) gets true once saved.
    void save_to(DocumentId id, const std::string& path, std::function<void(bool)> done = {});

    // How a chosen name is looked at, on a worker thread: look_at_path unless a test sets another.
    using Looker = std::function<PathLook(const std::string&)>;
    void set_looker(Looker looker) { looker_ = std::move(looker); }

    // Closing a tab: looks at the document's file first (for at most look_limit_ms), then closes a
    // document that needs no save at once, or asks Save / Close Without Saving / Cancel for one
    // with unsaved changes or a file gone from disk (the wording follows close_case()). While the
    // document saves, the close waits for the end of that save, and is given up if it goes wrong.
    void request_close(DocumentId id);

    // Quitting: looks at the file of every document first; then asks about each document that
    // needs a save (unsaved changes or a file gone from disk) in turn, selecting its tab; Save
    // and Close Without Saving go on to the next, Cancel (or a failed save) stops. When none is
    // left, quit runs from the main loop. Saves under way end before the first question, or have
    // look_limit_ms to; one that goes wrong stops the quit. A document whose save has not ended by
    // then is asked about too, edited or not: its file may be half written. A second call does
    // nothing, except while the save that the quit's own question started has not ended: then the
    // quit begins again, so that a disk which never answers does not keep the program running.
    void ask_before_quit(std::function<void()> quit);

    // Called by DocumentTabs when a save ended (wired in MainWindow).
    void on_saved(DocumentId id, DocumentSaver::Outcome outcome, const std::string& error);

    // Called by DocumentTabs when the file of a save is read back late (wired in MainWindow).
    void on_read_back_late(DocumentId id);

private:
    struct Pending {
        std::string path;
        TextFormat format;
        std::function<void(bool)> done;
    };

    void start(DocumentId id, const std::string& path, bool overwrite_changes,
               std::function<void(bool)> done);
    // The look of save_to() has ended (save_controller_place.cpp).
    void save_looked(DocumentId id, const std::string& path, const PathLook& look,
                     std::function<void(bool)> done);
    void finish(DocumentId id, DocumentSaver::Outcome outcome, const std::string& error);
    void finish_written(DocumentId id, DocumentSaver::Outcome outcome, const Pending& pending);
    void tell_read_back(DocumentId id);
    void go_on_after_save(DocumentId id, bool well);
    void ask_save_anyway(DocumentId id, const Pending& pending);
    void save_decided(DocumentId id, std::function<void(bool)> done);
    void ask_undecided(DocumentId id, std::size_t places, std::function<void(bool)> done);
    std::size_t undecided(DocumentId id) const;
    void wait_for_saves();
    void look_at(DocumentId id, std::function<void(FileLook)> done);
    void continue_close(DocumentId id, FileLook look);
    void quit_looked(DocumentId id, FileLook look);
    void next_quit_question();
    void defer(std::function<void()> work);
    static void on_chosen(GObject* source, GAsyncResult* result, gpointer ticket);
    static void run_deferred(gpointer ticket);

    GtkWindow* parent_; // borrowed
    DocumentList& list_;
    DocumentTabs& tabs_;
    Callbacks callbacks_;
    gtkx::ObjectPtr<GCancellable> cancellable_; // cancels an open Save As dialog
    std::map<DocumentId, Pending> pending_;     // saves in progress
    DocumentId choosing_ = 0;                   // the document the Save As dialog is for
    std::function<void(bool)> choosing_done_;
    bool quitting_ = false;
    std::vector<DocumentId> quit_skipped_;      // answered Close Without Saving while quitting
    std::map<DocumentId, FileLook> quit_looks_; // what the look at each file found, at quit
    std::size_t quit_waiting_ = 0;              // looks at quit that have not answered yet
    std::set<DocumentId> closing_;              // tabs whose close waits for their look
    std::set<DocumentId> close_after_save_;     // tabs whose close waits for their save
    bool quit_after_saves_ = false;             // the questions at quit wait for the saves
    bool quit_waited_ = false;                  // they have waited their time
    bool quit_asking_ = false;                  // a question at quit is open
    unsigned quit_round_ = 0;                   // ask_before_quit() has begun this many times
    DocumentId quit_saving_ = 0;                // the document that the quit's question saves
    unsigned save_anyway_open_ = 0;             // "Save Anyway?" questions that are open
    unsigned look_limit_ms_;
    GlibTimer save_wait_; // the time that a quit waits for the saves
    std::function<void()> quit_;
    std::vector<std::function<void()>> deferred_;
    bool idle_pending_ = false;
    LookLimit look_limit_;                         // callbacks_.look with its time limit
    Looker looker_ = look_at_path;                 // set_looker()
    BackgroundScope looks_;                        // the looks of save_to(); none after this
    gtkx::AsyncGuard<SaveController> guard_{this}; // last member: it goes first
};

} // namespace vermilion::ui
