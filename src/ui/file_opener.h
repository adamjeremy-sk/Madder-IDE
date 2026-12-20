// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// File > Open: the file dialog, the check of the file's bytes, and the question before opening.

#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/open_arguments.h"
#include "core/open_messages.h"
#include "core/open_queue.h"
#include "core/settings_keys.h"
#include "core/text_scan.h"
#include "ui/background_task.h"
#include "ui/file_probe.h"
#include "ui/gtkx/async_guard.h"
#include "ui/gtkx/object_ptr.h"

namespace vermilion::ui {

class FileOpener {
public:
    struct Callbacks {
        std::function<void(const std::string&)> message; // a line for the status bar
        // An error for a dialog: message and detail.
        std::function<void(const std::string&, const std::string&)> error;
        // Selects the file's tab if it is already open; true when it was.
        std::function<bool(const std::string&)> select_if_open;
        // Opens the checked file (path, title, scan) in a new tab. The last argument is the
        // queue's mark for the file (core/open_queue.h): whether it goes on the recent list when
        // it has opened.
        std::function<void(const std::string&, const std::string&, const ScanResult&, bool)> open;
        // The queue is empty again: every file asked for is opened, refused or cancelled.
        std::function<void()> idle;
        // A file inside an open encrypted project (path, title, its project): it was neither
        // checked nor opened, and the receiver hands it over or refuses it
        // (core/editor_program.h). Without one, such a file is only skipped.
        std::function<void(const std::string&, const std::string&, const EncryptedPlace&)>
            encrypted = {};
    };

    // parent is borrowed; it must outlive this object.
    FileOpener(GtkWindow* parent, Callbacks callbacks);
    ~FileOpener();

    FileOpener(const FileOpener&) = delete;
    FileOpener& operator=(const FileOpener&) = delete;

    // Shows the file dialog, then opens the chosen file.
    void choose();

    // Checks the files at paths (absolute), one after the other in this order, and opens them,
    // asking first when one is over the large-file limit (before its check, which then runs only
    // after Open Anyway) or, once it is checked, looks binary or has a very long line, so a large
    // binary file is asked about twice. Each path is first looked at (look_at_path in
    // core/open_arguments.h) on a worker thread, so that a network share that does not answer
    // holds up the files behind it, not the window (LB-25). A path inside an open encrypted
    // project (PathLook::place), whatever it is, goes to Callbacks::encrypted then and is never
    // read. A path that is missing, a folder or not a regular file is refused then with a status
    // line and an error, and the next file goes on. Files asked for while one is being looked at or
    // checked wait their turn. `remember` is handed to Callbacks::open for each of them (the tabs
    // reopened at a start pass false: they do not go on the recent list).
    void open_paths(const std::vector<std::string>& paths, bool remember = true);

    // The same for one file.
    void open_path(const std::string& path);

    // The longest line, in characters, that opens without a question (open_warning in
    // core/text_scan.h). Files that are checked after the call use it; until the first call it is
    // kDefaultLongLineLimit. The settings give it (ui/appearance_host.h).
    void set_long_line_limit(std::uint64_t limit) { long_line_limit_ = limit; }

    // The size, in megabytes of 1,048,576 bytes, above which opening a file asks first, before
    // its check (over_large_file_limit in core/text_scan.h). Files started after the call use it;
    // until the first call it is settings::kLargeFileLimitDefault. The settings give it
    // (ui/appearance_host.h).
    void set_large_file_limit(std::uint64_t limit_mb) { large_file_limit_ = limit_mb; }

    // How a question is put: its message, its detail, its buttons (the last is Cancel) and what to
    // do with the index of the chosen button. Without one, a dialog over the parent asks
    // (ask in ui/close_dialog.h).
    using Asker = std::function<void(const std::string&, const std::string&,
                                     const std::vector<std::string>&, std::function<void(int)>)>;

    // For the tests: every question goes to `asker` instead of a dialog.
    void set_asker(Asker asker) { asker_ = std::move(asker); }

    // How a path is looked at, on a worker thread: look_at_path unless a test sets another.
    using Looker = std::function<PathLook(const std::string&)>;

    // For the tests: the paths opened after the call are looked at by `looker`.
    void set_looker(Looker looker) { looker_ = std::move(looker); }

    // How long the check of the latest file checked took, from its start to
    // its end, in microseconds; 0 before the first check. Callbacks::open reads it for the file
    // it opens: the next check starts only after that file is done. A file that is already
    // open is not checked.
    std::int64_t check_us() const { return check_us_; }

private:
    static void on_chosen(GObject* source, GAsyncResult* result, gpointer ticket);
    void on_checked(const std::string& path, const std::string& title,
                    const FileProbe::Result& result);
    // Starts the next waiting file, until one needs time (a check) or none is left.
    void pump();
    // Starts one file with a look at its path; false when it is already open.
    bool start(const std::string& path);
    // The look has ended: refuses the file, asks first when it is over the large-file limit, or
    // starts its check.
    void on_looked(const std::string& path, const PathLook& look);
    // Starts the check of a file that may be opened.
    void begin_check(const std::string& path, const std::string& title);
    // Puts a question with Open Anyway and Cancel through asker_, or a dialog over parent_.
    void put_question(const OpenQuestion& question, std::function<void(int)> on_answer);
    // The file that was started is done; goes on with the next.
    void file_done();

    GtkWindow* parent_; // borrowed
    Callbacks callbacks_;
    gtkx::ObjectPtr<GCancellable> cancellable_; // cancels an open file dialog
    OpenQueue queue_;
    std::unique_ptr<FileProbe> probe_;
    std::int64_t check_started_us_ = 0; // when the check of the current file began
    std::int64_t check_us_ = 0;         // check_us()
    std::uint64_t long_line_limit_ = kDefaultLongLineLimit;
    std::uint64_t large_file_limit_ = static_cast<std::uint64_t>(settings::kLargeFileLimitDefault);
    Asker asker_;                              // set_asker(); empty: a dialog
    Looker looker_ = look_at_path;             // set_looker()
    BackgroundScope looks_;                    // the look on its way; no answer after this object
    gtkx::AsyncGuard<FileOpener> guard_{this}; // last member: it goes first
};

} // namespace vermilion::ui
