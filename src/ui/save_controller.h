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
    };

    // parent, list and tabs are borrowed and must outlive this object. look_limit_ms: how long a
    // look may take before a close or a quit goes on without it (the tests pass shorter limits).
    SaveController(GtkWindow* parent, DocumentList& list, DocumentTabs& tabs, Callbacks callbacks,
                   unsigned look_limit_ms = kLookLimitMs);
    ~SaveController();

    SaveController(const SaveController&) = delete;
    SaveController& operator=(const SaveController&) = delete;

    // File > Save: Save As for an untitled document. done (optional) gets true once saved.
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
    // with unsaved changes or a file gone from disk (the wording follows close_case()).
    void request_close(DocumentId id);

    // Quitting: looks at the file of every document first; then asks about each document that
    // needs a save (unsaved changes or a file gone from disk) in turn, selecting its tab; Save
    // and Close Without Saving go on to the next, Cancel (or a failed save) stops. When none is
    // left, quit runs from the main loop.
    void ask_before_quit(std::function<void()> quit);

    // Called by DocumentTabs when a save ended (wired in MainWindow).
    void on_saved(DocumentId id, DocumentSaver::Outcome outcome, const std::string& error);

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
    std::function<void()> quit_;
    std::vector<std::function<void()>> deferred_;
    bool idle_pending_ = false;
    LookLimit look_limit_;                         // callbacks_.look with its time limit
    Looker looker_ = look_at_path;                 // set_looker()
    BackgroundScope looks_;                        // the looks of save_to(); none after this
    gtkx::AsyncGuard<SaveController> guard_{this}; // last member: it goes first
};

} // namespace vermilion::ui
