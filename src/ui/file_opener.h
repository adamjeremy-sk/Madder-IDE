// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// File > Open: the file dialog, the check of the file's bytes, and the question before opening.

#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/open_arguments.h"
#include "core/open_messages.h"
#include "core/open_queue.h"
#include "core/settings_keys.h"
#include "core/text_scan.h"
#include "ui/background_task.h"
#include "ui/file_probe.h"
#include "ui/glib_timer.h"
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
        // Opens the checked file (path, title, scan) in a new tab. The last argument is its batch's
        // mark (OpenBatch::remember): whether it goes on the recent list when it has opened. A
        // file for which late() gives a batch opens in its place among the tabs, behind.
        std::function<void(const std::string&, const std::string&, const ScanResult&, bool)> open;
        // Every file asked for is opened, refused or cancelled, but for those that are late: runs
        // again when one of them has come.
        std::function<void()> idle;
        // A file inside an open encrypted project (path, title, its project): it was neither
        // checked nor opened, and the receiver hands it over or refuses it
        // (core/editor_program.h). Without one, such a file is only skipped.
        std::function<void(const std::string&, const std::string&, const EncryptedPlace&)>
            encrypted = {};
        // Whether the file has a tab, without selecting it: its path is then not looked at, and a
        // late file is left alone. Without one, no file has.
        std::function<bool(const std::string&)> is_open = {};
    };

    // parent is borrowed; it must outlive this object.
    FileOpener(GtkWindow* parent, Callbacks callbacks);
    ~FileOpener();

    FileOpener(const FileOpener&) = delete;
    FileOpener& operator=(const FileOpener&) = delete;

    // Shows the file dialog, then opens the chosen file.
    void choose();

    // Looks at the paths of `batch` (absolute) all together and opens the files, in this order and
    // one after the other. A path whose look does not answer (a network share that is down, a disk
    // that spins up; LB-31) holds the files behind it back for kOrderWaitMs, then they go ahead of
    // it; after kSilentMs a line on the status bar names it. Such a file is late: it opens once it
    // answers, in its place among the tabs, without coming to the front. The same holds for a file
    // whose check reads nothing for kCheckWaitMs while others wait, or for kSilentMs, since its
    // share went silent after the look. Checking a file asks
    // first when one is over the large-file limit (before its check, which then runs only
    // after Open Anyway) or, once it is checked, looks binary or has a very long line, so a large
    // binary file is asked about twice. The looks (look_at_path in core/open_arguments.h) run on
    // threads of their own, at most OpenQueue::kLooksAtOnce at a time. A path inside an open
    // encrypted project (PathLook::place), whatever it is, goes to Callbacks::encrypted then and is
    // never read. A path that is missing, a folder or not a regular file is refused then: with
    // OpenBatch::refused, or without one with a status line and an error. Files asked for while one
    // is checked wait their turn.
    void open_batch(OpenBatch batch);

    // The same for `paths`, with `remember` for each of them.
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

    // For the tests: runs on the worker before a file's check opens it.
    void set_check_start(std::function<void(const std::string&)> start) {
        check_start_ = std::move(start);
    }

    // How long the check of the latest file checked took, from its start to
    // its end, in microseconds; 0 before the first check. Callbacks::open reads it for the file
    // it opens: the next check starts only after that file is done. A file that is already
    // open is not checked.
    std::int64_t check_us() const { return check_us_; }

    // The batch of the file that Callbacks::open opens now, when the file is late: its place is
    // among its neighbours there (core/batch_place.h). Null otherwise.
    const OpenBatch* late() const;

    // True while a file that is late has not come.
    bool waiting() const { return !queue_.empty(); }

    // The files of kept batches (OpenBatch::kept) that have not come back yet.
    std::vector<OpenQueue::Kept> kept_waiting() const { return queue_.kept_waiting(); }

    // How long the files behind a path that does not answer wait for it, so that the usual open,
    // where the answers come at almost the same time, keeps the order.
    static constexpr unsigned kOrderWaitMs = 250;
    // How long a check may read nothing while other files wait for it: longer, since a check reads
    // the file itself.
    static constexpr unsigned kCheckWaitMs = 1000;
    // How long a path may be silent before the status bar says so.
    static constexpr unsigned kSilentMs = 5000;

    // For the tests: shorter waits.
    void set_waits(unsigned order_ms, unsigned silent_ms, unsigned check_ms = kCheckWaitMs);

private:
    static void on_chosen(GObject* source, GAsyncResult* result, gpointer ticket);
    // The check of the file with this ticket has ended: it goes on if the file is still the one
    // whose turn it is, or takes a turn again when it was set aside.
    void on_probed(std::uint64_t ticket, const FileProbe::Result& result);
    // Opens the checked file whose turn it is, asks first, or reports why it cannot be read.
    void on_checked(const FileProbe::Result& result);
    // Looks whether the check goes on; one that hangs is set aside, so that the others open.
    void watch_check();
    // Starts the looks that may start, then the next answered file, until one needs time (a check)
    // or none is left; sets the two waits for the paths that are silent.
    void pump();
    void start_looks();
    void set_timers();
    // The paths that have been silent for kSilentMs: they are late from now on.
    void on_silent();
    // Takes up the file whose turn it is; false when it is done at once (open already, refused) or
    // went back into the queue.
    bool start();
    bool is_open(const std::string& path) const;
    // The look has ended: refuses the file, asks first when it is over the large-file limit, or
    // starts its check. False when it is done with that.
    bool on_looked(const std::string& path, const PathLook& look);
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
    std::optional<OpenTurn> turn_; // the file being opened, while the queue is busy
    bool idle_told_ = false;       // Callbacks::idle has run since the last file
    unsigned order_wait_ms_ = kOrderWaitMs;
    unsigned silent_ms_ = kSilentMs;
    GlibTimer order_wait_;             // runs while answered files wait for one that is silent
    GlibTimer silent_;                 // runs until the oldest look has been silent for silent_ms_
    std::unique_ptr<FileProbe> probe_; // of the current file
    // A check that hung and was set aside; its result once it has ended.
    struct Aside {
        std::unique_ptr<FileProbe> probe;
        std::int64_t started_us = 0;
        std::optional<FileProbe::Result> result = {};
    };
    std::map<std::uint64_t, Aside> asides_; // by the file's ticket
    unsigned check_wait_ms_ = kCheckWaitMs;
    GlibTimer check_watch_;             // runs while the current file is checked
    std::uint64_t check_progress_ = 0;  // FileProbe::progress() when it last grew
    std::int64_t check_moved_us_ = 0;   // and when that was
    std::int64_t check_started_us_ = 0; // when the check of the current file began
    std::int64_t check_us_ = 0;         // check_us()
    std::uint64_t long_line_limit_ = kDefaultLongLineLimit;
    std::uint64_t large_file_limit_ = static_cast<std::uint64_t>(settings::kLargeFileLimitDefault);
    Asker asker_;                                         // set_asker(); empty: a dialog
    Looker looker_ = look_at_path;                        // set_looker()
    std::function<void(const std::string&)> check_start_; // set_check_start()
    BackgroundScope looks_; // the looks on their way; no answer after this object
    gtkx::AsyncGuard<FileOpener> guard_{this}; // last member: it goes first
};

} // namespace vermilion::ui
