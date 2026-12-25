// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Adam Hainstock (@adamjeremy-sk)
// Opens the one diff window for every request, compares the two sides off the main loop and shows
// the result; Refresh compares again; each request hears when its sides are read and when the
// window closes.

#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/diff_job.h"
#include "core/editor_look.h"
#include "core/settings_keys.h"
#include "core/translate.h"
#include "ui/background_task.h"
#include "ui/diff_window.h"
#include "ui/gtkx/signal.h"

namespace vermilion::ui {

// The status line while the two sides are read and compared (both panes are empty then).
inline constexpr const char* kDiffComparingMessage = tr_later("Comparing...");
// The status line when a comparison cannot start because what a side comes from is gone (Refresh
// after the document was closed); both panes are empty and the titles stay.
inline constexpr const char* kDiffGoneMessage =
    tr_later("Cannot compare again: the document was closed.");

// The time of day that the pane titles carry: "12:04:31".
using DiffClock = std::function<std::string()>;

// The status line when a choice comes too late: the text is no longer the one compared, or cannot
// be changed just then.
inline constexpr const char* kDiffChoiceLateMessage = tr_later(
    "The document had changed or was busy, so nothing was chosen. It has been compared again.");
// After the last open place, after a choice was taken back, and when there is none to take back.
inline constexpr const char* kDiffAllDecidedMessage = tr_later("Every place is decided.");
inline constexpr const char* kDiffTakenBackMessage = tr_later("The last choice was taken back.");
inline constexpr const char* kDiffNothingToTakeBackMessage =
    tr_later("Nothing to take back: no choice was made here, or the document has changed since.");

// The time of day of `time` (borrowed) in its own time zone: the hour from 00 to 23, the minutes
// and the seconds, two digits each: "09:04:31", "21:05:09". A null `time` gives an empty text and
// logs nothing.
std::string time_of_day(GDateTime* time);

// time_of_day() of the local time now.
std::string local_time_text();

// A pane title: `label`, a space, then `time` in brackets: "On disk: main.cpp (12:04:31)".
std::string diff_title(std::string_view label, std::string_view time);

// The one diff window of the program and the comparisons shown in it (M2.6; plan section 2,
// "Owner"). Owned by the application, not by a main window, because `vermilion --diff` has no
// main window; a main window borrows it. Every request reuses the window while it is open. A
// comparison takes both sides on the main loop (the snapshot), then reads and compares them on
// a worker thread, one BackgroundScope per comparison at Normal priority, and fills the panes on
// the main loop. A new comparison (a new request, or Refresh) and closing the window cancel the
// one in progress: its result is never shown. Main loop only.
class DiffLauncher {
public:
    // A choice made in the window, for the document.
    struct Made {
        DiffChange change;
        DiffChoice choice = DiffChoice::UseLeft;
        std::optional<MergeEdit> edit; // what it changes, in lines of the right text; or nothing
        bool places_hold = false;      // the left text is the one that the open places name
    };

    // One request for a comparison: the banner's Show diff, the compares of the Tools menu, the
    // recovery question's Compare, or `vermilion --diff`.
    struct Request {
        // The main window (borrowed; may be null). The window opens transient for it and is
        // destroyed with it. A later request with another parent that is not null makes the open
        // window transient for that one (and destroyed with it); a request with none leaves the
        // open window's parent as it is.
        GtkWindow* parent = nullptr;
        // The pane titles without their time: "On disk: main.cpp", "In the editor: main.cpp".
        std::string left_label;
        std::string right_label;
        // Called on the main loop at the start of every comparison of this request (the first,
        // and each Refresh): both sides afresh, or nothing when what a side comes from is gone (a
        // closed document). Empty counts as nothing. It may read long_line_limit() but must not
        // call the launcher otherwise.
        std::function<std::optional<DiffRequest>()> take;
        // May be empty. Called on the main loop at the start of every comparison of this request,
        // before take(), which then waits until `ready` is called: at once or later, on the main
        // loop. For a side that has to be asked for (the clipboard). `ready` may be called or
        // dropped after the comparison it belongs to has been replaced or the launcher has gone:
        // it then does nothing.
        std::function<void(std::function<void()> ready)> prepare = {};
        // May be empty. The status line when take() gives nothing, instead of kDiffGoneMessage.
        std::function<std::string()> gone = {};
        // May be empty. Called once: when the first comparison of this request has read both
        // sides (the snapshot is taken: the files may go), before they are compared; or, when the
        // request ends before that, at once: a later request replaces it, the window closes, or
        // its first take() gives nothing. It must not call the launcher. (`vermilion --diff`
        // returns when it is called, amendment A2.)
        std::function<void()> read;
        // May be empty (every part): the right side is then only looked at. The document whose text
        // take() gave as the right side, for the choices made in the window (core/diff_choice.h).
        struct Target {
            // Whether its text can be changed at all; asked at each comparison.
            std::function<bool()> can_change;
            // Makes a choice in the text of the latest take(). False when the text is another one
            // by now or cannot be changed just then; nothing is done then.
            std::function<bool(const Made&)> choose;
            // Takes the latest choice back; false when there is none, or the text has changed
            // since.
            std::function<bool()> take_back;
        };
        Target target = {};
        // May be empty. Watches both sides from each comparison on: `changed` is called, once is
        // enough, with a line for the window when a text is not as it was taken. The watch ends
        // when what is returned is destroyed.
        std::function<std::shared_ptr<void>(std::function<void(const std::string&)> changed)>
            watch = {};
        // May be empty. The recovery question's return (amendment A3): called once, when the
        // window closes (Escape, the title bar's close button), whatever it shows by then; kept
        // when later requests replace what the window shows. Every return kept is called, in the
        // order the requests came, after the launcher has let go of the window, so a return may
        // call compare() again. Never called when the window goes because its parent is destroyed
        // (Quit ends the recovery walk) or because the launcher is destroyed.
        std::function<void()> closed;
    };

    // No window until the first request. `app` (borrowed) must outlive the launcher. `clock`
    // gives the time for the titles at the start of each comparison; empty means
    // local_time_text().
    explicit DiffLauncher(GtkApplication* app, DiffClock clock = {});
    // Cancels the comparison in progress and destroys the window if it is open, calling nothing:
    // no read, no return.
    ~DiffLauncher();

    DiffLauncher(const DiffLauncher&) = delete;
    DiffLauncher& operator=(const DiffLauncher&) = delete;

    // Starts a comparison for `request`, which becomes the current one. First calls the read of
    // the request it replaces, if that has not been called, and keeps `request.closed`. Opens the
    // window if it is not open (a DiffWindow over request.parent whose refresh starts a new
    // comparison of the current request, with the look of the last apply_look() if there was
    // one), and shows it or brings it forward. Then starts a comparison: the one in progress is
    // cancelled, prepare(), when there is one, is waited for with kDiffComparingMessage and empty
    // panes, and take() is called; when it gives nothing, the status line shows the request's
    // gone() or kDiffGoneMessage with empty panes and the read is called; otherwise both titles
    // become diff_title() of their label and the clock's time, the status line shows
    // kDiffComparingMessage with empty panes, the panes take the syntax_file of their side
    // (DiffView::set_syntax_files, design item 17), and the worker reads both sides (read_sides),
    // then, back on the main loop, the read is called and the worker compares them (compare_sides).
    // The report is then shown in the view (DiffView::show), which fills the panes in slices.
    void compare(Request request);

    // The look of the panes: kept for later windows and applied to the open one at once
    // (DiffView::apply_look).
    void apply_look(const EditorLook& look);
    // The font has another size (the zoom): the open window measures its line numbers again.
    void font_changed();

    // The long-line limit of Settings, given with the look (by the main window, or by the diff
    // window's own appearance while there is no main window), for the requests that read it in
    // their take() (`vermilion --diff`). settings::kLongLineLimitDefault until it is first set.
    void set_long_line_limit(std::uint64_t limit) { long_line_limit_ = limit; }
    std::uint64_t long_line_limit() const { return long_line_limit_; }

    // Makes `choice` for `change` of the report shown, through the request's target, and compares
    // again quietly (DiffView::show_again()): the next change to visit becomes the current one.
    // When the text has changed since it was compared, nothing is chosen: both sides are compared
    // again and the status line says so. Does nothing while a comparison runs.
    void choose(const DiffChange& change, DiffChoice choice);
    // Takes the latest choice back and compares again in the same way.
    void take_back();

    // The window while it is open, else null (borrowed).
    DiffWindow* window() const { return window_.get(); }
    // True from the start of a comparison until its report is in both panes; false once it is
    // cancelled, when take() gave nothing, and while no window is open.
    bool busy() const { return busy_; }

private:
    // Creates the window over `parent` (may be null), gives it the kept look and watches its
    // "destroy".
    void open_window(GtkWindow* parent);
    // A new comparison of the current request (compare() and Refresh): prepares it, if it asks
    // for that.
    void start();
    // The same after a choice: nothing is prepared again (the clipboard may hold another text by
    // now), and the window shows what it shows until the report is there.
    void start_again(std::size_t right_line, std::string message);
    // Takes both sides and has the worker read them.
    void take_sides();
    // On the main loop after the worker has read both sides: calls the read, then compares them
    // on the worker.
    void on_read(DiffSnapshot snapshot);
    // On the main loop with the worker's report: shows it.
    void on_report(DiffReport report);
    // The window's "destroy" (Escape, the title bar's close button, its parent destroyed): lets
    // go of the window, the request and the comparison, then calls the read if it is still
    // pending, then the returns unless the parent is being destroyed.
    void on_destroyed();
    // Calls the current request's read if it has not been called, and forgets it.
    void release_read();

    GtkApplication* app_; // borrowed
    DiffClock clock_;
    std::optional<EditorLook> look_; // the last apply_look()
    std::uint64_t long_line_limit_ = settings::kLongLineLimitDefault;
    std::unique_ptr<DiffWindow> window_;
    gtkx::SignalConnection window_destroy_;
    GtkWindow* parent_ = nullptr; // the open window's parent (borrowed), or null
    Request current_;             // the request the window shows; its `closed` is in returns_
    std::vector<std::function<void()>> returns_; // the returns kept, in the order they came
    bool busy_ = false;
    // The comparison that a request's prepare() works for: gone once another one starts, the window
    // closes or the launcher goes, and `ready` then does nothing.
    std::shared_ptr<bool> prepared_;
    // Set for a comparison after a choice: where to go in the right text, and what to say.
    struct Again {
        std::size_t right_line = 0;
        std::string message;
        bool had_place = false; // the report before it had an open place
    };
    std::optional<Again> again_;
    std::shared_ptr<const DiffSnapshot> compared_; // the sides of the report shown, or to come
    std::vector<std::size_t> chosen_lines_;        // where each choice was made, for take_back()
    std::shared_ptr<void> watch_; // of the current request, while a report is shown
    // Declared last, so it goes first: no worker result arrives while the rest is torn down.
    std::unique_ptr<BackgroundScope> scope_;
};

} // namespace vermilion::ui
